// Форматирование hex для отладочного лога (контракт: docs/architecture.md, раздел 6).
#include "aura_hex.h"

size_t aura_format_hex(const uint8_t* data, size_t len, char* out, size_t out_size) {
    if (out == nullptr || out_size == 0) {
        return 0;
    }

    static const char kDigits[] = "0123456789ABCDEF";
    size_t pos = 0;

    if (data != nullptr) {
        for (size_t i = 0; i < len; ++i) {
            // Нужно: разделитель (кроме первого байта) + 2 цифры + место под '\0'
            const size_t need = (i == 0 ? 0u : 1u) + 2u;
            if (pos + need + 1u > out_size) {
                break;  // целый байт не помещается — останавливаемся
            }
            if (i != 0) {
                out[pos++] = ' ';
            }
            out[pos++] = kDigits[(data[i] >> 4) & 0x0F];
            out[pos++] = kDigits[data[i] & 0x0F];
        }
    }

    out[pos] = '\0';
    return pos;
}
