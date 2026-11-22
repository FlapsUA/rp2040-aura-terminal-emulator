// aura_normalize_out_report (раздел 4 контракта).
#include <unity.h>
#include <cstdint>
#include <cstddef>
#include <cstring>

#include "config.h"
#include "aura_usb.h"
#include "test_groups.h"

namespace {

const uint8_t SENTINEL = 0xA5;

// Заполнить выходной буфер «мусором», чтобы проверить, что функция пишет все 64 байта
// (или не пишет ничего при false).
void fill_sentinel(uint8_t* out) { std::memset(out, SENTINEL, AURA_REPORT_SIZE); }

// Входные данные с узнаваемым узором: src[i] = (i * 7 + 1) & 0xFF.
void fill_pattern(uint8_t* buf, size_t n) {
    for (size_t i = 0; i < n; ++i) buf[i] = static_cast<uint8_t>(i * 7 + 1);
}

// Проверить, что out не изменён.
void assert_untouched(const uint8_t* out) {
    for (size_t i = 0; i < AURA_REPORT_SIZE; ++i) TEST_ASSERT_EQUAL_HEX8(SENTINEL, out[i]);
}

// Проверить: out[0..n) == expect[0..n), остальное до 64 — нули.
void assert_data_then_zeros(const uint8_t* expect, size_t n, const uint8_t* out) {
    if (n > 0) TEST_ASSERT_EQUAL_HEX8_ARRAY(expect, out, n);
    for (size_t i = n; i < AURA_REPORT_SIZE; ++i) TEST_ASSERT_EQUAL_HEX8(0, out[i]);
}

}  // namespace

// (а) report_id = 0xEC, 1 байт данных: команда в out[0], остальные 63 байта обнулены.
static void test_norm_a_len1_zero_padded() {
    uint8_t buf[1] = {0x82};
    uint8_t out[AURA_REPORT_SIZE];
    fill_sentinel(out);
    TEST_ASSERT_TRUE(aura_normalize_out_report(AURA_REPORT_ID, buf, 1, out));
    assert_data_then_zeros(buf, 1, out);
}

// (а) несколько промежуточных длин: копия данных + дополнение нулями.
static void test_norm_a_partial_lengths() {
    const size_t lens[] = {2, 5, 17, 33, 63};
    for (size_t len : lens) {
        uint8_t buf[64];
        fill_pattern(buf, sizeof(buf));
        uint8_t out[AURA_REPORT_SIZE];
        fill_sentinel(out);
        TEST_ASSERT_TRUE(aura_normalize_out_report(AURA_REPORT_ID, buf, len, out));
        assert_data_then_zeros(buf, len, out);
    }
}

// (а) ровно 64 байта: копия один в один.
static void test_norm_a_len64_exact() {
    uint8_t buf[64];
    fill_pattern(buf, sizeof(buf));
    uint8_t out[AURA_REPORT_SIZE];
    fill_sentinel(out);
    TEST_ASSERT_TRUE(aura_normalize_out_report(AURA_REPORT_ID, buf, 64, out));
    TEST_ASSERT_EQUAL_HEX8_ARRAY(buf, out, 64);
}

// (а) данные начинаются с 0xEC: при report_id == 0xEC ничего не отрезается.
static void test_norm_a_first_byte_ec_not_stripped() {
    uint8_t buf[3] = {0xEC, 0x82, 0x11};
    uint8_t out[AURA_REPORT_SIZE];
    fill_sentinel(out);
    TEST_ASSERT_TRUE(aura_normalize_out_report(AURA_REPORT_ID, buf, 3, out));
    assert_data_then_zeros(buf, 3, out);
}

// (а) больше 64 байт: лишние отбрасываются, берутся первые 64.
static void test_norm_a_overlong_truncated() {
    const size_t lens[] = {65, 70, 128};
    for (size_t len : lens) {
        uint8_t buf[128];
        fill_pattern(buf, sizeof(buf));
        uint8_t out[AURA_REPORT_SIZE];
        fill_sentinel(out);
        TEST_ASSERT_TRUE(aura_normalize_out_report(AURA_REPORT_ID, buf, len, out));
        TEST_ASSERT_EQUAL_HEX8_ARRAY(buf, out, 64);
    }
}

// (б) report_id = 0, buf[0] = 0xEC, len 2: ID отрезан, команда в out[0], остальное нули.
static void test_norm_b_len2_strip_id() {
    uint8_t buf[2] = {0xEC, 0xB0};
    uint8_t out[AURA_REPORT_SIZE];
    fill_sentinel(out);
    TEST_ASSERT_TRUE(aura_normalize_out_report(0, buf, 2, out));
    assert_data_then_zeros(buf + 1, 1, out);
}

// (б) промежуточные длины: данные со сдвигом на 1 + нули.
static void test_norm_b_partial_lengths() {
    const size_t lens[] = {3, 10, 40, 64};
    for (size_t len : lens) {
        uint8_t buf[65];
        fill_pattern(buf, sizeof(buf));
        buf[0] = AURA_REPORT_ID;
        uint8_t out[AURA_REPORT_SIZE];
        fill_sentinel(out);
        TEST_ASSERT_TRUE(aura_normalize_out_report(0, buf, len, out));
        assert_data_then_zeros(buf + 1, len - 1, out);
    }
}

// (б) ровно 65 байт (типичный пакет hidapi): out = buf[1..64].
static void test_norm_b_len65_exact() {
    uint8_t buf[65];
    fill_pattern(buf, sizeof(buf));
    buf[0] = AURA_REPORT_ID;
    uint8_t out[AURA_REPORT_SIZE];
    fill_sentinel(out);
    TEST_ASSERT_TRUE(aura_normalize_out_report(0, buf, 65, out));
    TEST_ASSERT_EQUAL_HEX8_ARRAY(buf + 1, out, 64);
}

// (б) больше 65 байт: после отрезания ID берутся первые 64, остальное отбрасывается.
static void test_norm_b_overlong_truncated() {
    const size_t lens[] = {66, 80, 128};
    for (size_t len : lens) {
        uint8_t buf[128];
        fill_pattern(buf, sizeof(buf));
        buf[0] = AURA_REPORT_ID;
        uint8_t out[AURA_REPORT_SIZE];
        fill_sentinel(out);
        TEST_ASSERT_TRUE(aura_normalize_out_report(0, buf, len, out));
        TEST_ASSERT_EQUAL_HEX8_ARRAY(buf + 1, out, 64);
    }
}

// false: report_id, отличный и от 0xEC, и от 0. out не тронут.
static void test_norm_false_other_report_id() {
    uint8_t buf[65];
    fill_pattern(buf, sizeof(buf));
    buf[0] = AURA_REPORT_ID;  // даже если первый байт похож на ID
    const uint8_t ids[] = {0x01, 0xEB, 0xED, 0xFF};
    for (uint8_t id : ids) {
        uint8_t out[AURA_REPORT_SIZE];
        fill_sentinel(out);
        TEST_ASSERT_FALSE(aura_normalize_out_report(id, buf, 64, out));
        assert_untouched(out);
    }
}

// false: len == 0 в обоих вариантах. out не тронут.
static void test_norm_false_len0() {
    uint8_t buf[2] = {0xEC, 0x82};
    uint8_t out[AURA_REPORT_SIZE];
    fill_sentinel(out);
    TEST_ASSERT_FALSE(aura_normalize_out_report(AURA_REPORT_ID, buf, 0, out));
    assert_untouched(out);
    TEST_ASSERT_FALSE(aura_normalize_out_report(0, buf, 0, out));
    assert_untouched(out);
}

// false: вариант (б) с первым байтом, отличным от 0xEC. out не тронут.
static void test_norm_false_b_wrong_first_byte() {
    const uint8_t firsts[] = {0x00, 0x82, 0xEB, 0xED, 0xFF};
    for (uint8_t f : firsts) {
        uint8_t buf[65];
        fill_pattern(buf, sizeof(buf));
        buf[0] = f;
        uint8_t out[AURA_REPORT_SIZE];
        fill_sentinel(out);
        TEST_ASSERT_FALSE(aura_normalize_out_report(0, buf, 65, out));
        assert_untouched(out);
        TEST_ASSERT_FALSE(aura_normalize_out_report(0, buf, 2, out));
        assert_untouched(out);
    }
}

// false: buf == nullptr при ненулевой длине, в обоих вариантах. out не тронут.
static void test_norm_false_nullptr() {
    uint8_t out[AURA_REPORT_SIZE];
    fill_sentinel(out);
    TEST_ASSERT_FALSE(aura_normalize_out_report(AURA_REPORT_ID, nullptr, 64, out));
    assert_untouched(out);
    TEST_ASSERT_FALSE(aura_normalize_out_report(0, nullptr, 65, out));
    assert_untouched(out);
    TEST_ASSERT_FALSE(aura_normalize_out_report(AURA_REPORT_ID, nullptr, 0, out));
    assert_untouched(out);
}

// false: вариант (б) с len == 1 — только ID без данных. out не тронут.
static void test_norm_false_b_len1_id_only() {
    uint8_t buf[1] = {AURA_REPORT_ID};
    uint8_t out[AURA_REPORT_SIZE];
    fill_sentinel(out);
    TEST_ASSERT_FALSE(aura_normalize_out_report(0, buf, 1, out));
    assert_untouched(out);
}

void run_normalize_tests() {
    RUN_TEST(test_norm_false_b_len1_id_only);
    RUN_TEST(test_norm_a_len1_zero_padded);
    RUN_TEST(test_norm_a_partial_lengths);
    RUN_TEST(test_norm_a_len64_exact);
    RUN_TEST(test_norm_a_first_byte_ec_not_stripped);
    RUN_TEST(test_norm_a_overlong_truncated);
    RUN_TEST(test_norm_b_len2_strip_id);
    RUN_TEST(test_norm_b_partial_lengths);
    RUN_TEST(test_norm_b_len65_exact);
    RUN_TEST(test_norm_b_overlong_truncated);
    RUN_TEST(test_norm_false_other_report_id);
    RUN_TEST(test_norm_false_len0);
    RUN_TEST(test_norm_false_b_wrong_first_byte);
    RUN_TEST(test_norm_false_nullptr);
}
