// Нормализация OUT-репорта (контракт: docs/architecture.md, раздел 4).
#include "aura_usb.h"

bool aura_normalize_out_report(uint8_t report_id, const uint8_t* buf, size_t len,
                               uint8_t out[AURA_REPORT_SIZE]) {
    if (buf == nullptr || out == nullptr || len == 0) {
        return false;
    }

    const uint8_t* data = nullptr;
    size_t data_len = 0;

    if (report_id == AURA_REPORT_ID) {
        // (а) TinyUSB уже отделил Report ID: buf — чистые данные
        data = buf;
        data_len = len;
    } else if (report_id == 0) {
        // (б) ID пришёл первым байтом буфера — отрезаем его.
        // len == 1 означает «только ID, без данных» — это не пакет.
        if (len < 2 || buf[0] != AURA_REPORT_ID) {
            return false;
        }
        data = buf + 1;
        data_len = len - 1;
    } else {
        return false;
    }

    // Лишнее сверх 64 байт отбрасываем, недостающее дополняем нулями
    const size_t copy_len = data_len < AURA_REPORT_SIZE ? data_len : AURA_REPORT_SIZE;
    std::memcpy(out, data, copy_len);
    if (copy_len < AURA_REPORT_SIZE) {
        std::memset(out + copy_len, 0, AURA_REPORT_SIZE - copy_len);
    }
    return true;
}
