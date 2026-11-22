// Нормализация OUT-репортов и очередь пакетов (контракт: docs/architecture.md, раздел 4).
// Чистый C++17: без Arduino и TinyUSB.
#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>

#include "config.h"

// Приводит OUT-репорт из TinyUSB к 64 байтам без Report ID.
// Допустимые варианты входа:
//  (а) report_id == AURA_REPORT_ID, buf — данные без ID, len >= 1 (сверх 64 — обрезается, true);
//  (б) report_id == 0, buf[0] == AURA_REPORT_ID, len >= 2 — ID стоит первым байтом, его надо отрезать
//      (сверх 65 — обрезается, true). Вариант (б) с len == 1 (только ID, без данных) → false.
// Недостающие до 64 байт дополняются нулями. Лишние байты сверх 64 (после отрезания ID) отбрасываются.
// Возвращает false (и out не трогает) для всего остального: другой report_id, len == 0,
// вариант (б) с buf[0] != 0xEC, buf == nullptr.
bool aura_normalize_out_report(uint8_t report_id, const uint8_t* buf, size_t len,
                               uint8_t out[AURA_REPORT_SIZE]);

// Кольцевая очередь пакетов: один писатель (USB-колбэк), один читатель (loop()).
// Без блокировок. Индексы — свободно растущие 32-битные счётчики (переполнение безопасно,
// т.к. N — степень двойки и делит 2^32), поэтому ёмкость ровно N пакетов.
// Используются только атомарные load/store (без read-modify-write): на Cortex-M0+ (RP2040)
// нет инструкций LDREX/STREX, а load/store 32-битных слов атомарны и lock-free.
template <size_t N>
class AuraPacketQueue {
    static_assert(N >= 2 && (N & (N - 1)) == 0, "N должен быть степенью двойки");

public:
    AuraPacketQueue() : head_(0), tail_(0), dropped_(0) {}

    AuraPacketQueue(const AuraPacketQueue&) = delete;
    AuraPacketQueue& operator=(const AuraPacketQueue&) = delete;

    // Вызывается только писателем. false, если очередь полна (пакет отброшен).
    bool push(const uint8_t pkt[AURA_REPORT_SIZE]) {
        const uint32_t head = head_.load(std::memory_order_relaxed);  // свой индекс
        const uint32_t tail = tail_.load(std::memory_order_acquire);  // слот освобождён читателем
        if (static_cast<uint32_t>(head - tail) >= static_cast<uint32_t>(N)) {
            // dropped_ меняет только писатель, поэтому load+store без RMW корректны
            dropped_.store(dropped_.load(std::memory_order_relaxed) + 1u, std::memory_order_relaxed);
            return false;
        }
        std::memcpy(slots_[head & kMask], pkt, AURA_REPORT_SIZE);
        head_.store(head + 1u, std::memory_order_release);  // публикуем данные слота
        return true;
    }

    // Вызывается только читателем. false, если пусто.
    bool pop(uint8_t pkt[AURA_REPORT_SIZE]) {
        const uint32_t tail = tail_.load(std::memory_order_relaxed);  // свой индекс
        const uint32_t head = head_.load(std::memory_order_acquire);  // видим данные писателя
        if (head == tail) {
            return false;
        }
        std::memcpy(pkt, slots_[tail & kMask], AURA_REPORT_SIZE);
        tail_.store(tail + 1u, std::memory_order_release);  // отдаём слот писателю
        return true;
    }

    bool empty() const {
        return head_.load(std::memory_order_acquire) == tail_.load(std::memory_order_acquire);
    }

    // Сколько push вернули false с момента создания
    uint32_t dropped() const { return dropped_.load(std::memory_order_relaxed); }

private:
    static constexpr uint32_t kMask = static_cast<uint32_t>(N - 1);

    uint8_t slots_[N][AURA_REPORT_SIZE];
    std::atomic<uint32_t> head_;     // пишет только писатель
    std::atomic<uint32_t> tail_;     // пишет только читатель
    std::atomic<uint32_t> dropped_;  // пишет только писатель
};

using AuraRxQueue = AuraPacketQueue<AURA_RX_QUEUE_DEPTH>;
