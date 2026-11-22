// Драйвер WS2812/WS2812B на PIO + DMA (решение: docs/adr/0001-led-output-pio-dma.md).
#include "ws2812_pio.h"

#include <cstring>

#include "hardware/clocks.h"
#include "hardware/dma.h"
#include "pico/time.h"
#include "ws2812.pio.h"  // генерируется pioasm из src/ws2812.pio при сборке

namespace {

constexpr float kBitRateHz = 800000.0f;  // 800 кГц
constexpr uint32_t kCyclesPerBit = ws2812_T1 + ws2812_T2 + ws2812_T3;  // 10 тактов на бит
constexpr uint32_t kBitsPerLed = 24;

// Длительность одного LED на линии с запасом: номинал 24 * 1,25 мкс = 30 мкс; берём 31 мкс
// (+3%) на неточность дробного делителя. Плюс фиксированный запас на старт DMA/первый pull.
constexpr uint32_t kLedTimeUs = 31;
constexpr uint32_t kStartMarginUs = 10;

// Смещение программы в каждом блоке PIO и признак, что она загружена
uint g_program_offset[NUM_PIOS] = {};
bool g_program_loaded[NUM_PIOS] = {};

}  // namespace

bool Ws2812Pio::init(uint pin, PIO pio, uint sm) {
    if (ready_ || pio == nullptr) {
        return ready_;
    }
    const uint pio_idx = pio_get_index(pio);
    if (pio_sm_is_claimed(pio, sm)) {
        return false;
    }

    // Программа общая для всех state machine блока PIO — загружаем один раз
    if (!g_program_loaded[pio_idx]) {
        if (!pio_can_add_program(pio, &ws2812_program)) {
            return false;
        }
        g_program_offset[pio_idx] = pio_add_program(pio, &ws2812_program);
        g_program_loaded[pio_idx] = true;
    }
    const uint offset = g_program_offset[pio_idx];

    const int dma = dma_claim_unused_channel(false);
    if (dma < 0) {
        return false;
    }
    pio_sm_claim(pio, sm);

    // Пин: под управлением PIO, выход, в покое низкий уровень (side-set 0 при ожидании данных)
    pio_gpio_init(pio, pin);
    pio_sm_set_consecutive_pindirs(pio, sm, pin, 1, true);

    pio_sm_config c = ws2812_program_get_default_config(offset);
    sm_config_set_sideset_pins(&c, pin);
    // Сдвиг влево (старший бит первым), autopull по 24 битам: из слова берутся биты 31..8 = G,R,B
    sm_config_set_out_shift(&c, false, true, kBitsPerLed);
    // Только передача — объединяем FIFO: 8 слов вместо 4
    sm_config_set_fifo_join(&c, PIO_FIFO_JOIN_TX);
    // Такт PIO = 1 / (800 кГц * 10) = 125 нс
    const float div = static_cast<float>(clock_get_hz(clk_sys)) / (kBitRateHz * static_cast<float>(kCyclesPerBit));
    sm_config_set_clkdiv(&c, div);

    pio_sm_init(pio, sm, offset, &c);
    pio_sm_set_enabled(pio, sm, true);

    // DMA: 32-битные слова из buf_ (инкремент чтения) в TX FIFO (адрес фиксирован), темп — по DREQ SM
    dma_channel_config dc = dma_channel_get_default_config(static_cast<uint>(dma));
    channel_config_set_transfer_data_size(&dc, DMA_SIZE_32);
    channel_config_set_read_increment(&dc, true);
    channel_config_set_write_increment(&dc, false);
    channel_config_set_dreq(&dc, pio_get_dreq(pio, sm, true));
    dma_channel_configure(static_cast<uint>(dma), &dc, &pio->txf[sm], buf_, 0, false);

    pio_ = pio;
    sm_ = sm;
    dma_ = dma;
    idle_at_us_ = time_us_64() + AURA_LED_RESET_US;  // первый кадр — после паузы сброса
    ready_ = true;
    return true;
}

bool Ws2812Pio::busy() const {
    if (!ready_) {
        return false;
    }
    if (dma_channel_is_busy(static_cast<uint>(dma_))) {
        return true;  // DMA ещё читает buf_
    }
    if (!pio_sm_is_tx_fifo_empty(pio_, sm_)) {
        return true;  // в FIFO остались слова
    }
    // FIFO пуст, но последнее слово ещё сдвигается из OSR, затем нужна пауза сброса.
    // Момент окончания рассчитан в show() по длине кадра.
    return time_us_64() < idle_at_us_;
}

bool Ws2812Pio::show(const uint32_t* grb, size_t n) {
    if (!ready_ || grb == nullptr || busy()) {
        return false;
    }
    if (n > kMaxLeds) {
        n = kMaxLeds;
    }
    if (n == 0) {
        return true;
    }
    // DMA сейчас не активен (busy() == false), поэтому buf_ можно перезаписать
    std::memcpy(buf_, grb, n * sizeof(uint32_t));

    const uint64_t now = time_us_64();
    idle_at_us_ = now + kStartMarginUs + static_cast<uint64_t>(n) * kLedTimeUs + AURA_LED_RESET_US;
    dma_channel_transfer_from_buffer_now(static_cast<uint>(dma_), buf_, static_cast<uint32_t>(n));
    return true;
}
