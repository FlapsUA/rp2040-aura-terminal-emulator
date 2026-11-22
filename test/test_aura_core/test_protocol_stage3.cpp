// AuraProtocol, этап 3 (раздел 11 контракта): связь с AuraLightState, readback 0xDB выключен.
#include <unity.h>
#include <cstdint>
#include <cstddef>
#include <cstring>

#include "config.h"
#include "aura_light.h"
#include "aura_protocol.h"
#include "light_helpers.h"
#include "test_groups.h"

using namespace lh;

namespace {

const uint8_t RS = 0xA5;

bool call(AuraProtocol& p, const uint8_t* pkt, uint8_t* reply) {
    std::memset(reply, RS, AURA_REPORT_SIZE);
    return p.handle(pkt, reply);
}

void assert_reply_untouched(const uint8_t* reply) {
    for (size_t i = 0; i < AURA_REPORT_SIZE; ++i) TEST_ASSERT_EQUAL_HEX8(RS, reply[i]);
}

void make_req(uint8_t cmd, uint8_t* pkt) {
    std::memset(pkt, 0, AURA_REPORT_SIZE);
    pkt[0] = cmd;
}

}  // namespace

// 0x40 через протокол доходит до light (OpenRGB-кадр), ответа нет.
static void test_p3_direct_reaches_light() {
    AuraLightState light;
    light.consumeDirty();
    AuraProtocol p(AURA_FW_VERSION, AURA_REPORTED_CHANNELS, &light);
    uint8_t pkt[AURA_REPORT_SIZE], reply[AURA_REPORT_SIZE];
    for (size_t off = 0; off < LEDS; off += 20) {
        make_direct_simple(pkt, 1, off, 20, off + 20 >= LEDS, 201);
        TEST_ASSERT_FALSE(call(p, pkt, reply));
        assert_reply_untouched(reply);
    }
    const AuraChannelState& c = light.channel(1);
    assert_pattern(c.frame, 0, LEDS, 201);
    TEST_ASSERT_EQUAL_UINT32(1, c.frames);
    TEST_ASSERT_EQUAL_HEX8(AURA_MODE_DIRECT, c.mode);
    TEST_ASSERT_TRUE(light.consumeDirty());
}

// 0x3B через протокол доходит до light, ответа нет.
static void test_p3_effect_reaches_light() {
    AuraLightState light;
    light.consumeDirty();
    AuraProtocol p(AURA_FW_VERSION, AURA_REPORTED_CHANNELS, &light);
    uint8_t pkt[AURA_REPORT_SIZE], reply[AURA_REPORT_SIZE];
    make_effect(pkt, 2, AURA_MODE_RAINBOW, 11, 22, 33);
    TEST_ASSERT_FALSE(call(p, pkt, reply));
    assert_reply_untouched(reply);
    const AuraChannelState& c = light.channel(2);
    TEST_ASSERT_EQUAL_HEX8(AURA_MODE_RAINBOW, c.mode);
    TEST_ASSERT_EQUAL_HEX8(11, c.r);
    TEST_ASSERT_EQUAL_HEX8(22, c.g);
    TEST_ASSERT_EQUAL_HEX8(33, c.b);
    TEST_ASSERT_TRUE(light.consumeDirty());
}

// С light ответы на 0x82/0xB0 прежние; они не меняют light.
static void test_p3_fw_and_table_with_light() {
    AuraLightState light;
    light.consumeDirty();
    Snapshot before;
    take(light, before);
    AuraProtocol p("AUTA0-S072-0101", 4, &light);
    uint8_t pkt[AURA_REPORT_SIZE], reply[AURA_REPORT_SIZE], exp[AURA_REPORT_SIZE];

    make_req(0x82, pkt);
    TEST_ASSERT_TRUE(call(p, pkt, reply));
    std::memset(exp, 0, sizeof(exp));
    exp[0] = 0x02;
    std::memcpy(exp + 1, "AUTA0-S072-0101", 15);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(exp, reply, AURA_REPORT_SIZE);

    make_req(0xB0, pkt);
    TEST_ASSERT_TRUE(call(p, pkt, reply));
    std::memset(exp, 0, sizeof(exp));
    exp[0] = 0x30;
    exp[5] = 4;
    exp[6] = 0x1F;  // правка 3.1: маска каналов
    exp[10] = 0x5A; // правка 3.1: 90 LED (reply[9] = 0)
    TEST_ASSERT_EQUAL_HEX8_ARRAY(exp, reply, AURA_REPORT_SIZE);

    assert_same(light, before);
    TEST_ASSERT_FALSE(light.consumeDirty());
}

// Прочие команды (0x35, 0x36, 0x3F, 0x52, 0x00, 0xFF) не меняют light.
static void test_p3_other_commands_ignore_light() {
    AuraLightState light;
    light.consumeDirty();
    Snapshot before;
    take(light, before);
    AuraProtocol p(AURA_FW_VERSION, AURA_REPORTED_CHANNELS, &light);
    const uint8_t cmds[] = {0x35, 0x36, 0x3F, 0x52, 0x00, 0xFF};
    uint8_t pkt[AURA_REPORT_SIZE], reply[AURA_REPORT_SIZE];
    for (uint8_t c : cmds) {
        // Тело как у 0x40 с apply — чтобы перепутанная обработка была заметна.
        make_direct_simple(pkt, 0, 0, 20, true, 211);
        pkt[0] = c;
        TEST_ASSERT_FALSE(call(p, pkt, reply));
        assert_reply_untouched(reply);
    }
    assert_same(light, before);
    TEST_ASSERT_FALSE(light.consumeDirty());
}

// 2-аргументный конструктор: 0x40/0x3B принимаются без ответа и без падения; 0x82/0xB0 работают.
static void test_p3_two_arg_ctor() {
    AuraProtocol p(AURA_FW_VERSION, AURA_REPORTED_CHANNELS);
    uint8_t pkt[AURA_REPORT_SIZE], reply[AURA_REPORT_SIZE];
    make_direct_simple(pkt, 0, 0, 20, true, 221);
    TEST_ASSERT_FALSE(call(p, pkt, reply));
    assert_reply_untouched(reply);
    make_effect(pkt, 0, AURA_MODE_STATIC, 1, 2, 3);
    TEST_ASSERT_FALSE(call(p, pkt, reply));
    assert_reply_untouched(reply);
    make_req(0x82, pkt);
    TEST_ASSERT_TRUE(call(p, pkt, reply));
    TEST_ASSERT_EQUAL_HEX8(0x02, reply[0]);
    make_req(0xB0, pkt);
    TEST_ASSERT_TRUE(call(p, pkt, reply));
    TEST_ASSERT_EQUAL_HEX8(0x30, reply[0]);
    TEST_ASSERT_EQUAL_HEX8(AURA_REPORTED_CHANNELS, reply[5]);
}

// 3-аргументный конструктор с light == nullptr ведёт себя как 2-аргументный.
static void test_p3_null_light() {
    AuraProtocol p(AURA_FW_VERSION, AURA_REPORTED_CHANNELS, nullptr);
    uint8_t pkt[AURA_REPORT_SIZE], reply[AURA_REPORT_SIZE];
    make_direct_simple(pkt, 0, 0, 20, true, 231);
    TEST_ASSERT_FALSE(call(p, pkt, reply));
    assert_reply_untouched(reply);
    make_effect(pkt, 0, AURA_MODE_STATIC, 1, 2, 3);
    TEST_ASSERT_FALSE(call(p, pkt, reply));
    assert_reply_untouched(reply);
    make_req(0xDB, pkt);
    TEST_ASSERT_FALSE(call(p, pkt, reply));
    assert_reply_untouched(reply);
    make_req(0x82, pkt);
    TEST_ASSERT_TRUE(call(p, pkt, reply));
    TEST_ASSERT_EQUAL_HEX8(0x02, reply[0]);
}

// 0xDB при AURA_DEBUG_READBACK == 0 — обычная неизвестная команда, даже с light.
static void test_p3_readback_disabled() {
#if AURA_DEBUG_READBACK == 0
    AuraLightState light;
    send_openrgb_frame(light, 0, LEDS, 241);
    light.consumeDirty();
    Snapshot before;
    take(light, before);
    AuraProtocol p(AURA_FW_VERSION, AURA_REPORTED_CHANNELS, &light);
    uint8_t pkt[AURA_REPORT_SIZE], reply[AURA_REPORT_SIZE];
    for (uint8_t ch = 0; ch < AURA_TOTAL_CHANNELS + 1; ++ch) {
        make_req(0xDB, pkt);
        pkt[1] = ch;
        TEST_ASSERT_FALSE(call(p, pkt, reply));
        assert_reply_untouched(reply);
    }
    assert_same(light, before);
    TEST_ASSERT_FALSE(light.consumeDirty());
#else
    TEST_IGNORE_MESSAGE("AURA_DEBUG_READBACK != 0: readback is checked in test_readback");
#endif
}

// 0x3C через протокол доходит до light (onSpeed), ответа нет.
static void test_p3_speed_reaches_light() {
    AuraLightState light;
    light.consumeDirty();
    AuraProtocol p(AURA_FW_VERSION, AURA_REPORTED_CHANNELS, &light);
    uint8_t pkt[AURA_REPORT_SIZE], reply[AURA_REPORT_SIZE];
    make_speed(pkt, AURA_LOGO_CHANNEL, 0x02, 0x40);
    TEST_ASSERT_FALSE(call(p, pkt, reply));
    assert_reply_untouched(reply);
    TEST_ASSERT_EQUAL_HEX8(0x02, light.channel(AURA_LOGO_CHANNEL).speed_effect);
    TEST_ASSERT_EQUAL_HEX8(0x40, light.channel(AURA_LOGO_CHANNEL).speed);
    TEST_ASSERT_TRUE(light.consumeDirty());
    // Канал вне диапазона через протокол — без ответа и без изменений.
    Snapshot before;
    take(light, before);
    make_speed(pkt, AURA_TOTAL_CHANNELS, 1, 1);
    TEST_ASSERT_FALSE(call(p, pkt, reply));
    assert_reply_untouched(reply);
    assert_same(light, before);
    TEST_ASSERT_FALSE(light.consumeDirty());
}

// 0x3C без light (2 аргумента и nullptr): без ответа и без падения.
static void test_p3_speed_without_light() {
    AuraProtocol p2(AURA_FW_VERSION, AURA_REPORTED_CHANNELS);
    AuraProtocol p3(AURA_FW_VERSION, AURA_REPORTED_CHANNELS, nullptr);
    uint8_t pkt[AURA_REPORT_SIZE], reply[AURA_REPORT_SIZE];
    make_speed(pkt, 0, 1, 2);
    TEST_ASSERT_FALSE(call(p2, pkt, reply));
    assert_reply_untouched(reply);
    TEST_ASSERT_FALSE(call(p3, pkt, reply));
    assert_reply_untouched(reply);
}

// 0x40 и 0x3B для канала логотипа через протокол.
static void test_p3_logo_channel_via_protocol() {
    AuraLightState light;
    AuraProtocol p(AURA_FW_VERSION, AURA_REPORTED_CHANNELS, &light);
    uint8_t pkt[AURA_REPORT_SIZE], reply[AURA_REPORT_SIZE];
    make_direct_simple(pkt, AURA_LOGO_CHANNEL, 0, 1, true, 251);
    TEST_ASSERT_FALSE(call(p, pkt, reply));
    TEST_ASSERT_EQUAL_UINT32(1, light.channel(AURA_LOGO_CHANNEL).frames);
    assert_pattern(light.channel(AURA_LOGO_CHANNEL).frame, 0, 1, 251);
    make_effect(pkt, AURA_LOGO_CHANNEL, AURA_MODE_STATIC, 5, 6, 7);
    TEST_ASSERT_FALSE(call(p, pkt, reply));
    TEST_ASSERT_EQUAL_HEX8(AURA_MODE_STATIC, light.channel(AURA_LOGO_CHANNEL).mode);
    TEST_ASSERT_EQUAL_HEX8(6, light.channel(AURA_LOGO_CHANNEL).g);
}

void run_protocol_stage3_tests() {
    RUN_TEST(test_p3_speed_reaches_light);
    RUN_TEST(test_p3_speed_without_light);
    RUN_TEST(test_p3_logo_channel_via_protocol);
    RUN_TEST(test_p3_direct_reaches_light);
    RUN_TEST(test_p3_effect_reaches_light);
    RUN_TEST(test_p3_fw_and_table_with_light);
    RUN_TEST(test_p3_other_commands_ignore_light);
    RUN_TEST(test_p3_two_arg_ctor);
    RUN_TEST(test_p3_null_light);
    RUN_TEST(test_p3_readback_disabled);
}
