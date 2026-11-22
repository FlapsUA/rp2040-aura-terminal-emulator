// aura_format_hex (раздел 6 контракта).
// Для k целых байтов строка занимает 3k-1 символов + '\0' = 3k байт,
// поэтому при буфере размера s помещается k = min(len, s / 3) байтов.
#include <unity.h>
#include <cstdint>
#include <cstddef>
#include <cstring>

#include "config.h"
#include "aura_hex.h"
#include "test_groups.h"

namespace {

const char SENT = '#';

const uint8_t DATA[] = {0xEC, 0x82, 0x00, 0xAB, 0xCD, 0xEF, 0x0F, 0xF0, 0x9A};
const char* const DATA_HEX = "EC 82 00 AB CD EF 0F F0 9A";

// Проверить вызов с буфером out_size внутри большего буфера: результат, длина,
// и что за пределы out_size ничего не записано.
void check(const uint8_t* data, size_t len, size_t out_size, const char* expect) {
    char buf[256];
    std::memset(buf, SENT, sizeof(buf));
    size_t r = aura_format_hex(data, len, buf, out_size);
    TEST_ASSERT_EQUAL_size_t(std::strlen(expect), r);
    TEST_ASSERT_EQUAL_STRING(expect, buf);
    for (size_t i = out_size; i < sizeof(buf); ++i) TEST_ASSERT_EQUAL_CHAR(SENT, buf[i]);
}

}  // namespace

// Полный буфер: байты через один пробел, заглавные, без хвостового пробела.
static void test_hex_full_format() {
    check(DATA, sizeof(DATA), 200, DATA_HEX);
}

// Один байт — без пробелов вообще.
static void test_hex_single_byte() {
    const uint8_t one[] = {0x05};
    check(one, 1, 200, "05");
}

// Все значения байта: заглавные цифры A–F, ведущий ноль, формат каждого байта.
static void test_hex_all_byte_values_uppercase() {
    uint8_t all[256];
    for (unsigned i = 0; i < 256; ++i) all[i] = static_cast<uint8_t>(i);
    static char out[256 * 3 + 8];
    size_t r = aura_format_hex(all, 256, out, sizeof(out));
    TEST_ASSERT_EQUAL_size_t(256 * 3 - 1, r);
    TEST_ASSERT_EQUAL_CHAR('\0', out[r]);
    const char* digits = "0123456789ABCDEF";
    for (unsigned i = 0; i < 256; ++i) {
        TEST_ASSERT_EQUAL_CHAR(digits[i >> 4], out[i * 3]);
        TEST_ASSERT_EQUAL_CHAR(digits[i & 0xF], out[i * 3 + 1]);
        if (i != 255) TEST_ASSERT_EQUAL_CHAR(' ', out[i * 3 + 2]);
    }
    // Нет строчных букв.
    for (size_t i = 0; i < r; ++i) TEST_ASSERT_FALSE(out[i] >= 'a' && out[i] <= 'f');
}

// Полный 64-байтный пакет: длина 64*3-1 = 191.
static void test_hex_full_packet() {
    uint8_t pkt[AURA_REPORT_SIZE];
    std::memset(pkt, 0, sizeof(pkt));
    pkt[0] = 0x82;
    char out[AURA_REPORT_SIZE * 3];
    size_t r = aura_format_hex(pkt, sizeof(pkt), out, sizeof(out));
    TEST_ASSERT_EQUAL_size_t(AURA_REPORT_SIZE * 3 - 1, r);
    TEST_ASSERT_EQUAL_CHAR('\0', out[r]);
    TEST_ASSERT_EQUAL_MEMORY("82 00 00", out, 8);
    TEST_ASSERT_EQUAL_CHAR('0', out[r - 1]);
}

// Буфер ровно впритык (3k) — помещается всё.
static void test_hex_exact_fit() {
    check(DATA, sizeof(DATA), sizeof(DATA) * 3, DATA_HEX);
}

// Малые буферы: 1 и 2 — ни одного целого байта, только '\0'.
static void test_hex_tiny_buffers() {
    check(DATA, sizeof(DATA), 1, "");
    check(DATA, sizeof(DATA), 2, "");
}

// Буфер 3 — один байт "EC".
static void test_hex_buffer_3() {
    check(DATA, sizeof(DATA), 3, "EC");
}

// Буферы 4 и 5 — всё ещё один байт и без хвостового пробела.
static void test_hex_buffer_4_5_no_trailing_space() {
    check(DATA, sizeof(DATA), 4, "EC");
    check(DATA, sizeof(DATA), 5, "EC");
}

// Перебор размеров: усечение по целым байтам, k = min(len, s/3), без хвостового пробела.
static void test_hex_truncation_sweep() {
    for (size_t s = 1; s <= sizeof(DATA) * 3 + 5; ++s) {
        size_t k = s / 3;
        if (k > sizeof(DATA)) k = sizeof(DATA);
        char expect[64] = {0};
        if (k > 0) std::memcpy(expect, DATA_HEX, k * 3 - 1);
        check(DATA, sizeof(DATA), s, expect);
    }
}

// out_size == 0: возвращает 0 и ничего не пишет.
static void test_hex_out_size_zero() {
    char buf[16];
    std::memset(buf, SENT, sizeof(buf));
    TEST_ASSERT_EQUAL_size_t(0, aura_format_hex(DATA, sizeof(DATA), buf, 0));
    for (size_t i = 0; i < sizeof(buf); ++i) TEST_ASSERT_EQUAL_CHAR(SENT, buf[i]);
}

// len == 0: пустая строка, '\0' записан, возврат 0.
static void test_hex_len_zero() {
    check(DATA, 0, 16, "");
    check(DATA, 0, 1, "");
}

void run_hex_tests() {
    RUN_TEST(test_hex_full_format);
    RUN_TEST(test_hex_single_byte);
    RUN_TEST(test_hex_all_byte_values_uppercase);
    RUN_TEST(test_hex_full_packet);
    RUN_TEST(test_hex_exact_fit);
    RUN_TEST(test_hex_tiny_buffers);
    RUN_TEST(test_hex_buffer_3);
    RUN_TEST(test_hex_buffer_4_5_no_trailing_space);
    RUN_TEST(test_hex_truncation_sweep);
    RUN_TEST(test_hex_out_size_zero);
    RUN_TEST(test_hex_len_zero);
}
