// AuraPacketQueue (раздел 4 контракта).
// Ёмкость по контракту — N-1 или N пакетов; тесты допускают оба варианта.
#include <unity.h>
#include <cstdint>
#include <cstddef>
#include <cstring>

#include "config.h"
#include "aura_usb.h"
#include "test_groups.h"

namespace {

// Пакет, однозначно определяемый номером seq: все 64 байта зависят от seq,
// так что перепутанные или испорченные пакеты не совпадут.
void make_pkt(uint32_t seq, uint8_t* pkt) {
    for (size_t i = 0; i < AURA_REPORT_SIZE; ++i)
        pkt[i] = static_cast<uint8_t>((seq * 31u + i * 13u + (seq >> 8)) & 0xFF);
    pkt[0] = static_cast<uint8_t>(seq & 0xFF);
    pkt[1] = static_cast<uint8_t>((seq >> 8) & 0xFF);
}

void assert_pkt(uint32_t seq, const uint8_t* pkt) {
    uint8_t expect[AURA_REPORT_SIZE];
    make_pkt(seq, expect);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(expect, pkt, AURA_REPORT_SIZE);
}

// Заполнить очередь до отказа; вернуть число принятых пакетов (seq от first).
template <size_t N>
size_t fill_until_full(AuraPacketQueue<N>& q, uint32_t first) {
    uint8_t pkt[AURA_REPORT_SIZE];
    size_t accepted = 0;
    // Предел 2*N — страховка от бесконечного цикла, если push никогда не вернёт false.
    while (accepted < 2 * N) {
        make_pkt(first + static_cast<uint32_t>(accepted), pkt);
        if (!q.push(pkt)) break;
        ++accepted;
    }
    return accepted;
}

}  // namespace

// Новая очередь пуста, dropped == 0.
static void test_queue_initially_empty() {
    AuraPacketQueue<8> q;
    TEST_ASSERT_TRUE(q.empty());
    TEST_ASSERT_EQUAL_UINT32(0, q.dropped());
}

// pop из пустой очереди: false, буфер не изменяется, dropped не растёт.
static void test_queue_pop_empty() {
    AuraPacketQueue<8> q;
    uint8_t pkt[AURA_REPORT_SIZE];
    std::memset(pkt, 0x5A, sizeof(pkt));
    TEST_ASSERT_FALSE(q.pop(pkt));
    for (size_t i = 0; i < AURA_REPORT_SIZE; ++i) TEST_ASSERT_EQUAL_HEX8(0x5A, pkt[i]);
    TEST_ASSERT_TRUE(q.empty());
    TEST_ASSERT_EQUAL_UINT32(0, q.dropped());
}

// Один пакет: push -> не пусто -> pop возвращает тот же пакет -> пусто.
static void test_queue_single_roundtrip() {
    AuraPacketQueue<8> q;
    uint8_t in[AURA_REPORT_SIZE], out[AURA_REPORT_SIZE];
    make_pkt(42, in);
    TEST_ASSERT_TRUE(q.push(in));
    TEST_ASSERT_FALSE(q.empty());
    // Изменение исходного буфера после push не должно влиять на сохранённый пакет.
    std::memset(in, 0, sizeof(in));
    TEST_ASSERT_TRUE(q.pop(out));
    assert_pkt(42, out);
    TEST_ASSERT_TRUE(q.empty());
    TEST_ASSERT_FALSE(q.pop(out));
}

// FIFO: несколько пакетов выходят в порядке поступления.
static void test_queue_fifo_order() {
    AuraPacketQueue<8> q;
    uint8_t pkt[AURA_REPORT_SIZE];
    for (uint32_t s = 0; s < 5; ++s) {
        make_pkt(100 + s, pkt);
        TEST_ASSERT_TRUE(q.push(pkt));
    }
    for (uint32_t s = 0; s < 5; ++s) {
        TEST_ASSERT_FALSE(q.empty());
        TEST_ASSERT_TRUE(q.pop(pkt));
        assert_pkt(100 + s, pkt);
    }
    TEST_ASSERT_TRUE(q.empty());
    TEST_ASSERT_EQUAL_UINT32(0, q.dropped());
}

// Переполнение: ёмкость N-1 или N; лишние push -> false, dropped считает каждый отказ,
// принятые пакеты не испорчены и выходят по порядку.
static void test_queue_overflow() {
    constexpr size_t N = 8;
    AuraPacketQueue<N> q;
    size_t cap = fill_until_full(q, 0);
    TEST_ASSERT_TRUE_MESSAGE(cap == N - 1 || cap == N, "ёмкость должна быть N-1 или N");
    TEST_ASSERT_EQUAL_UINT32(1, q.dropped());  // один отказ в fill_until_full

    // Ещё несколько отказов подряд — каждый засчитывается.
    uint8_t pkt[AURA_REPORT_SIZE];
    for (uint32_t k = 0; k < 5; ++k) {
        make_pkt(1000 + k, pkt);
        TEST_ASSERT_FALSE(q.push(pkt));
        TEST_ASSERT_EQUAL_UINT32(2 + k, q.dropped());
    }

    // Содержимое: ровно cap пакетов с seq 0..cap-1, по порядку.
    for (size_t s = 0; s < cap; ++s) {
        TEST_ASSERT_TRUE(q.pop(pkt));
        assert_pkt(static_cast<uint32_t>(s), pkt);
    }
    TEST_ASSERT_TRUE(q.empty());
    TEST_ASSERT_FALSE(q.pop(pkt));
    TEST_ASSERT_EQUAL_UINT32(6, q.dropped());
}

// После освобождения одного места push снова проходит; dropped не уменьшается.
static void test_queue_push_after_pop_when_full() {
    constexpr size_t N = 4;
    AuraPacketQueue<N> q;
    size_t cap = fill_until_full(q, 0);
    TEST_ASSERT_TRUE(cap == N - 1 || cap == N);
    uint8_t pkt[AURA_REPORT_SIZE];
    TEST_ASSERT_TRUE(q.pop(pkt));
    assert_pkt(0, pkt);
    make_pkt(500, pkt);
    TEST_ASSERT_TRUE(q.push(pkt));
    TEST_ASSERT_EQUAL_UINT32(1, q.dropped());
    for (size_t s = 1; s < cap; ++s) {
        TEST_ASSERT_TRUE(q.pop(pkt));
        assert_pkt(static_cast<uint32_t>(s), pkt);
    }
    TEST_ASSERT_TRUE(q.pop(pkt));
    assert_pkt(500, pkt);
    TEST_ASSERT_TRUE(q.empty());
}

// Заворачивание индекса: по одному пакету туда-обратно много раз (много оборотов кольца).
static void test_queue_wrap_single_steps() {
    constexpr size_t N = 4;
    AuraPacketQueue<N> q;
    uint8_t pkt[AURA_REPORT_SIZE];
    for (uint32_t s = 0; s < 1000; ++s) {
        make_pkt(s, pkt);
        TEST_ASSERT_TRUE(q.push(pkt));
        TEST_ASSERT_FALSE(q.empty());
        TEST_ASSERT_TRUE(q.pop(pkt));
        assert_pkt(s, pkt);
        TEST_ASSERT_TRUE(q.empty());
    }
    TEST_ASSERT_EQUAL_UINT32(0, q.dropped());
}

// Заворачивание индекса пачками разного размера (до N-1, что гарантированно влезает),
// чтобы граница кольца приходилась на середину пачки в разных фазах.
static void test_queue_wrap_batches() {
    constexpr size_t N = 8;
    AuraPacketQueue<N> q;
    uint8_t pkt[AURA_REPORT_SIZE];
    uint32_t next_in = 0, next_out = 0;
    for (int round = 0; round < 300; ++round) {
        size_t batch = 1 + static_cast<size_t>(round % (N - 1));  // 1..N-1
        for (size_t i = 0; i < batch; ++i) {
            make_pkt(next_in++, pkt);
            TEST_ASSERT_TRUE(q.push(pkt));
        }
        for (size_t i = 0; i < batch; ++i) {
            TEST_ASSERT_TRUE(q.pop(pkt));
            assert_pkt(next_out++, pkt);
        }
        TEST_ASSERT_TRUE(q.empty());
    }
    TEST_ASSERT_EQUAL_UINT32(0, q.dropped());
}

// Многократное переполнение со сдвинутыми индексами: каждый раз ёмкость та же,
// содержимое целое, dropped накапливается.
static void test_queue_repeated_overflow_with_wrap() {
    constexpr size_t N = 4;
    AuraPacketQueue<N> q;
    uint8_t pkt[AURA_REPORT_SIZE];
    uint32_t seq = 0;
    size_t cap0 = 0;
    for (uint32_t round = 0; round < 50; ++round) {
        // Сдвиг фазы: протолкнуть 1 пакет насквозь.
        make_pkt(0xFFFF, pkt);
        TEST_ASSERT_TRUE(q.push(pkt));
        TEST_ASSERT_TRUE(q.pop(pkt));

        size_t cap = fill_until_full(q, seq);
        if (round == 0) {
            cap0 = cap;
            TEST_ASSERT_TRUE(cap0 == N - 1 || cap0 == N);
        }
        TEST_ASSERT_EQUAL(cap0, cap);
        TEST_ASSERT_EQUAL_UINT32(round + 1, q.dropped());
        for (size_t i = 0; i < cap; ++i) {
            TEST_ASSERT_TRUE(q.pop(pkt));
            assert_pkt(seq + static_cast<uint32_t>(i), pkt);
        }
        TEST_ASSERT_TRUE(q.empty());
        seq += static_cast<uint32_t>(cap);
    }
}

// Рабочий псевдоним AuraRxQueue: ёмкость AURA_RX_QUEUE_DEPTH-1 или AURA_RX_QUEUE_DEPTH.
static void test_queue_rx_alias_capacity() {
    AuraRxQueue q;
    TEST_ASSERT_TRUE(q.empty());
    size_t cap = fill_until_full(q, 7);
    TEST_ASSERT_TRUE(cap == AURA_RX_QUEUE_DEPTH - 1 || cap == AURA_RX_QUEUE_DEPTH);
    TEST_ASSERT_EQUAL_UINT32(1, q.dropped());
    uint8_t pkt[AURA_REPORT_SIZE];
    for (size_t i = 0; i < cap; ++i) {
        TEST_ASSERT_TRUE(q.pop(pkt));
        assert_pkt(7 + static_cast<uint32_t>(i), pkt);
    }
    TEST_ASSERT_TRUE(q.empty());
}

void run_queue_tests() {
    RUN_TEST(test_queue_initially_empty);
    RUN_TEST(test_queue_pop_empty);
    RUN_TEST(test_queue_single_roundtrip);
    RUN_TEST(test_queue_fifo_order);
    RUN_TEST(test_queue_overflow);
    RUN_TEST(test_queue_push_after_pop_when_full);
    RUN_TEST(test_queue_wrap_single_steps);
    RUN_TEST(test_queue_wrap_batches);
    RUN_TEST(test_queue_repeated_overflow_with_wrap);
    RUN_TEST(test_queue_rx_alias_capacity);
}
