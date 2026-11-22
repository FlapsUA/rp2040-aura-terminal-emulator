// AuraProtocol (раздел 5 контракта).
#include <unity.h>
#include <cstdint>
#include <cstddef>
#include <cstring>

#include "config.h"
#include "aura_protocol.h"
#include "test_groups.h"

namespace {

const uint8_t REPLY_SENTINEL = 0xA5;

// Запрос: pkt[0] = cmd, остальное нули.
void make_req(uint8_t cmd, uint8_t* pkt) {
    std::memset(pkt, 0, AURA_REPORT_SIZE);
    pkt[0] = cmd;
}

// Запрос: pkt[0] = cmd, остальное — мусор (зависит от seed).
void make_req_garbage(uint8_t cmd, uint8_t seed, uint8_t* pkt) {
    for (size_t i = 0; i < AURA_REPORT_SIZE; ++i)
        pkt[i] = static_cast<uint8_t>(seed + i * 37u + 0x11);
    pkt[0] = cmd;
}

// Ожидаемый ответ на 0x82 для строки fw (по контракту: обрезка до 15, нули до конца).
void expected_fw_reply(const char* fw, uint8_t* exp) {
    std::memset(exp, 0, AURA_REPORT_SIZE);
    exp[0] = 0x02;
    size_t n = std::strlen(fw);
    if (n > 15) n = 15;
    std::memcpy(exp + 1, fw, n);
}

// Ожидаемый ответ на 0xB0 (с правкой 3.1: маска каналов и число LED из config.h).
void expected_table_reply(uint8_t channels, uint8_t* exp) {
    std::memset(exp, 0, AURA_REPORT_SIZE);
    exp[0] = 0x30;
    exp[5] = channels;
    exp[6] = static_cast<uint8_t>(AURA_CHANNEL_MASK);
    exp[9] = static_cast<uint8_t>((AURA_TABLE_LEDS_PER_CHANNEL >> 8) & 0x0F);
    exp[10] = static_cast<uint8_t>(AURA_TABLE_LEDS_PER_CHANNEL & 0xFF);
}

// Вызвать handle с предзаполненным reply; проверить true и весь ответ целиком.
void assert_reply(AuraProtocol& p, const uint8_t* req, const uint8_t* exp) {
    uint8_t reply[AURA_REPORT_SIZE];
    std::memset(reply, REPLY_SENTINEL, sizeof(reply));
    TEST_ASSERT_TRUE(p.handle(req, reply));
    TEST_ASSERT_EQUAL_HEX8_ARRAY(exp, reply, AURA_REPORT_SIZE);
}

// Вызвать handle; проверить false и неизменность reply.
void assert_no_reply(AuraProtocol& p, const uint8_t* req) {
    uint8_t reply[AURA_REPORT_SIZE];
    std::memset(reply, REPLY_SENTINEL, sizeof(reply));
    TEST_ASSERT_FALSE(p.handle(req, reply));
    for (size_t i = 0; i < AURA_REPORT_SIZE; ++i) TEST_ASSERT_EQUAL_HEX8(REPLY_SENTINEL, reply[i]);
}

}  // namespace

// Значения констант enum из контракта.
static void test_proto_enum_values() {
    TEST_ASSERT_EQUAL_HEX8(0x82, AURA_CMD_FIRMWARE_VERSION);
    TEST_ASSERT_EQUAL_HEX8(0xB0, AURA_CMD_CONFIG_TABLE);
    TEST_ASSERT_EQUAL_HEX8(0x3B, AURA_CMD_EFFECT);
    TEST_ASSERT_EQUAL_HEX8(0x40, AURA_CMD_DIRECT);
    TEST_ASSERT_EQUAL_HEX8(0x02, AURA_REPLY_FIRMWARE);
    TEST_ASSERT_EQUAL_HEX8(0x30, AURA_REPLY_CONFIG_TABLE);
}

// 0x82 со строкой по умолчанию (15 символов): reply[0]=0x02, [1..15] строка, [16..63] нули.
static void test_proto_fw_default_15_chars() {
    AuraProtocol p(AURA_FW_VERSION, AURA_REPORTED_CHANNELS);
    uint8_t req[AURA_REPORT_SIZE], exp[AURA_REPORT_SIZE];
    make_req(0x82, req);
    expected_fw_reply("AUTA0-S072-0101", exp);
    assert_reply(p, req, exp);
    // Явно: последний байт поля версии — всегда ноль.
    TEST_ASSERT_EQUAL_HEX8(0, exp[16]);
}

// 0x82: строка длиннее 15 символов обрезается до 15, reply[16] == 0.
static void test_proto_fw_long_truncated() {
    const char* longs[] = {"0123456789ABCDEF", "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ"};
    for (const char* s : longs) {
        AuraProtocol p(s, 4);
        uint8_t req[AURA_REPORT_SIZE], exp[AURA_REPORT_SIZE];
        make_req(0x82, req);
        expected_fw_reply(s, exp);
        TEST_ASSERT_EQUAL_MEMORY("0123456789ABCDE", exp + 1, 15);
        assert_reply(p, req, exp);
    }
}

// 0x82: короткая строка дополняется нулями до конца ответа.
static void test_proto_fw_short_zero_padded() {
    const char* shorts[] = {"AB", "X", ""};
    for (const char* s : shorts) {
        AuraProtocol p(s, 4);
        uint8_t req[AURA_REPORT_SIZE], exp[AURA_REPORT_SIZE];
        make_req(0x82, req);
        expected_fw_reply(s, exp);
        assert_reply(p, req, exp);
    }
}

// 0x82: строка копируется в конструкторе — исходный буфер можно менять после создания.
static void test_proto_fw_copied_in_ctor() {
    char buf[32];
    std::strcpy(buf, "VER-1");
    AuraProtocol p(buf, 4);
    std::strcpy(buf, "ZZZZZZZZZZ");
    uint8_t req[AURA_REPORT_SIZE], exp[AURA_REPORT_SIZE];
    make_req(0x82, req);
    expected_fw_reply("VER-1", exp);
    assert_reply(p, req, exp);
}

// 0xB0: reply[0]=0x30, [5]=channels, [6]=маска, [9..10]=LED, всё остальное (в т.ч. [63]) нули;
// разные channels — маска и LED от channels не зависят.
static void test_proto_table_channels() {
    const uint8_t chans[] = {AURA_REPORTED_CHANNELS, 0, 1, 2, 3, 4, 8, 0x7F, 0xFF};
    for (uint8_t ch : chans) {
        AuraProtocol p(AURA_FW_VERSION, ch);
        uint8_t req[AURA_REPORT_SIZE], exp[AURA_REPORT_SIZE];
        make_req(0xB0, req);
        expected_table_reply(ch, exp);
        assert_reply(p, req, exp);
    }
}

// 0xB0 с конфигурацией по умолчанию — литеральные байты:
// reply[5]=4, reply[6]=0x1F (buf[7]), reply[9]=0, reply[10]=0x5A (90), остальное 0.
static void test_proto_table_default_is_4() {
    AuraProtocol p(AURA_FW_VERSION, AURA_REPORTED_CHANNELS);
    uint8_t req[AURA_REPORT_SIZE], reply[AURA_REPORT_SIZE], exp[AURA_REPORT_SIZE];
    make_req(0xB0, req);
    std::memset(reply, REPLY_SENTINEL, sizeof(reply));
    TEST_ASSERT_TRUE(p.handle(req, reply));
    std::memset(exp, 0, sizeof(exp));
    exp[0] = 0x30;
    exp[5] = 4;
    exp[6] = 0x1F;
    exp[9] = 0x00;
    exp[10] = 0x5A;
    TEST_ASSERT_EQUAL_HEX8_ARRAY(exp, reply, AURA_REPORT_SIZE);
}

// HAL Armoury Crate: число каналов = popcount(buf[7]) = popcount(reply[6]) == 5, при любом channels.
static void test_proto_table_hal_popcount() {
    const uint8_t chans[] = {AURA_REPORTED_CHANNELS, 0, 1, 5, 0xFF};
    for (uint8_t ch : chans) {
        AuraProtocol p(AURA_FW_VERSION, ch);
        uint8_t req[AURA_REPORT_SIZE], reply[AURA_REPORT_SIZE];
        make_req(0xB0, req);
        TEST_ASSERT_TRUE(p.handle(req, reply));
        int n = 0;
        for (uint8_t v = reply[6]; v; v &= static_cast<uint8_t>(v - 1)) ++n;
        TEST_ASSERT_EQUAL(5, n);
        TEST_ASSERT_EQUAL(AURA_TOTAL_CHANNELS, n);
    }
}

// Команды без ответа: false, reply не тронут (нулевые остальные байты и мусор).
static void test_proto_no_reply_commands() {
    AuraProtocol p(AURA_FW_VERSION, AURA_REPORTED_CHANNELS);
    const uint8_t cmds[] = {0x3B, 0x40, 0x35, 0x36, 0x3F, 0x52, 0x00, 0xFF};
    for (uint8_t c : cmds) {
        uint8_t req[AURA_REPORT_SIZE];
        make_req(c, req);
        assert_no_reply(p, req);
        make_req_garbage(c, c, req);
        assert_no_reply(p, req);
    }
}

// Все прочие коды (кроме 0x82 и 0xB0) — без ответа.
static void test_proto_no_reply_all_other_codes() {
    AuraProtocol p(AURA_FW_VERSION, AURA_REPORTED_CHANNELS);
    for (unsigned c = 0; c < 256; ++c) {
        if (c == 0x82 || c == 0xB0) continue;
        uint8_t req[AURA_REPORT_SIZE];
        make_req(static_cast<uint8_t>(c), req);
        assert_no_reply(p, req);
    }
}

// Ответ не зависит от мусора в байтах запроса [1..63].
static void test_proto_reply_ignores_garbage() {
    AuraProtocol p("AUTA0-S072-0101", 4);
    uint8_t req[AURA_REPORT_SIZE], exp_fw[AURA_REPORT_SIZE], exp_tb[AURA_REPORT_SIZE];
    expected_fw_reply("AUTA0-S072-0101", exp_fw);
    expected_table_reply(4, exp_tb);
    for (unsigned seed = 0; seed < 256; seed += 17) {
        make_req_garbage(0x82, static_cast<uint8_t>(seed), req);
        assert_reply(p, req, exp_fw);
        make_req_garbage(0xB0, static_cast<uint8_t>(seed), req);
        assert_reply(p, req, exp_tb);
        // Запрос, полностью заполненный 0xFF, кроме кода команды.
        std::memset(req, 0xFF, sizeof(req));
        req[0] = 0x82;
        assert_reply(p, req, exp_fw);
        req[0] = 0xB0;
        assert_reply(p, req, exp_tb);
    }
}

// Ответ не зависит от предыдущих пакетов (в т.ч. 0x3B/0x40 с данными) и повторяется.
static void test_proto_reply_independent_of_history() {
    AuraProtocol p("AUTA0-S072-0101", 4);
    uint8_t req[AURA_REPORT_SIZE], exp_fw[AURA_REPORT_SIZE], exp_tb[AURA_REPORT_SIZE];
    expected_fw_reply("AUTA0-S072-0101", exp_fw);
    expected_table_reply(4, exp_tb);

    const uint8_t history[] = {0x40, 0x3B, 0xB0, 0x82, 0x35, 0x36, 0x3F, 0x52, 0x00, 0xFF, 0x40};
    for (int pass = 0; pass < 3; ++pass) {
        for (uint8_t h : history) {
            uint8_t reply[AURA_REPORT_SIZE];
            make_req_garbage(h, static_cast<uint8_t>(h + pass), req);
            p.handle(req, reply);  // результат здесь не важен, только «история»

            make_req(0x82, req);
            assert_reply(p, req, exp_fw);
            make_req(0xB0, req);
            assert_reply(p, req, exp_tb);
        }
    }
}

// Запрос не изменяется при обработке (pkt — вход, const).
static void test_proto_request_not_modified() {
    AuraProtocol p(AURA_FW_VERSION, AURA_REPORTED_CHANNELS);
    const uint8_t cmds[] = {0x82, 0xB0, 0x3B, 0x40};
    for (uint8_t c : cmds) {
        uint8_t req[AURA_REPORT_SIZE], copy[AURA_REPORT_SIZE], reply[AURA_REPORT_SIZE];
        make_req_garbage(c, 0x5C, req);
        std::memcpy(copy, req, sizeof(req));
        p.handle(req, reply);
        TEST_ASSERT_EQUAL_HEX8_ARRAY(copy, req, AURA_REPORT_SIZE);
    }
}

void run_protocol_tests() {
    RUN_TEST(test_proto_enum_values);
    RUN_TEST(test_proto_fw_default_15_chars);
    RUN_TEST(test_proto_fw_long_truncated);
    RUN_TEST(test_proto_fw_short_zero_padded);
    RUN_TEST(test_proto_fw_copied_in_ctor);
    RUN_TEST(test_proto_table_channels);
    RUN_TEST(test_proto_table_default_is_4);
    RUN_TEST(test_proto_table_hal_popcount);
    RUN_TEST(test_proto_no_reply_commands);
    RUN_TEST(test_proto_no_reply_all_other_codes);
    RUN_TEST(test_proto_reply_ignores_garbage);
    RUN_TEST(test_proto_reply_independent_of_history);
    RUN_TEST(test_proto_request_not_modified);
}
