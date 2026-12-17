// aura_render_channel, aura_current_scale, aura_scale_rgb (этап 3, раздел 12 контракта).
#include <unity.h>
#include <cstdint>
#include <cstddef>
#include <cstring>
#include <vector>

#include "config.h"
#include "aura_light.h"
#include "aura_render.h"
#include "light_helpers.h"
#include "test_groups.h"

using namespace lh;

namespace {

const uint8_t SENT = 0xA5;

// Канал, собранный вручную: режим, цвет и frame с узором seed на всех 120 LED.
AuraChannelState make_channel(uint8_t mode, uint8_t r, uint8_t g, uint8_t b, uint32_t seed) {
    AuraChannelState ch;
    std::memset(&ch, 0, sizeof(ch));
    ch.mode = mode;
    ch.r = r;
    ch.g = g;
    ch.b = b;
    for (size_t led = 0; led < LEDS; ++led)
        for (size_t c = 0; c < 3; ++c) {
            ch.frame[led * 3 + c] = pat(seed, led, c);
            ch.direct[led * 3 + c] = pat(seed + 1000, led, c);  // direct отличается от frame
        }
    ch.frame_len = LEDS;
    return ch;
}

// Эталон aura_current_scale по формуле контракта (64-бит).
uint8_t ref_scale(const uint8_t* rgb, size_t nleds, uint32_t max_ma, uint32_t ma_per_color) {
    if (nleds == 0) return 255;
    uint64_t sum = 0;
    for (size_t i = 0; i < nleds * 3; ++i) sum += rgb[i];
    uint64_t est = sum * ma_per_color / 255;
    if (est <= max_ma) return 255;
    return static_cast<uint8_t>(255ull * max_ma / est);
}

}  // namespace

// ---------- aura_render_channel ----------

// OFF → все LED чёрные, независимо от цвета и frame; за nleds не пишет.
static void test_render_off_black() {
    AuraChannelState ch = make_channel(AURA_MODE_OFF, 200, 100, 50, 1);
    const size_t ns[] = {1, 50, LEDS, LEDS + 30};
    for (size_t n : ns) {
        std::vector<uint8_t> rgb((n + 4) * 3, SENT);
        aura_render_channel(ch, rgb.data(), n);
        for (size_t i = 0; i < n * 3; ++i) TEST_ASSERT_EQUAL_HEX8(0, rgb[i]);
        for (size_t i = n * 3; i < rgb.size(); ++i) TEST_ASSERT_EQUAL_HEX8(SENT, rgb[i]);
    }
}

// DIRECT → копия frame (не direct!).
static void test_render_direct_frame() {
    AuraChannelState ch = make_channel(AURA_MODE_DIRECT, 9, 9, 9, 2);
    std::vector<uint8_t> rgb((LEDS + 4) * 3, SENT);
    aura_render_channel(ch, rgb.data(), LEDS);
    assert_pattern(rgb.data(), 0, LEDS, 2);
    for (size_t i = LEDS * 3; i < rgb.size(); ++i) TEST_ASSERT_EQUAL_HEX8(SENT, rgb[i]);
}

// DIRECT, nleds < 120 → первые nleds из frame.
static void test_render_direct_short() {
    AuraChannelState ch = make_channel(AURA_MODE_DIRECT, 0, 0, 0, 3);
    std::vector<uint8_t> rgb(60 * 3, SENT);
    aura_render_channel(ch, rgb.data(), 50);
    assert_pattern(rgb.data(), 0, 50, 3);
    for (size_t i = 50 * 3; i < rgb.size(); ++i) TEST_ASSERT_EQUAL_HEX8(SENT, rgb[i]);
}

// DIRECT, nleds > 120 → 0..119 из frame, хвост ≥ LEDS чёрный.
static void test_render_direct_tail_black() {
    AuraChannelState ch = make_channel(AURA_MODE_DIRECT, 1, 2, 3, 4);
    const size_t n = LEDS + 37;
    std::vector<uint8_t> rgb((n + 2) * 3, SENT);
    aura_render_channel(ch, rgb.data(), n);
    assert_pattern(rgb.data(), 0, LEDS, 4);
    assert_zero(rgb.data(), LEDS, n);
    for (size_t i = n * 3; i < rgb.size(); ++i) TEST_ASSERT_EQUAL_HEX8(SENT, rgb[i]);
}

// Static и все прочие режимы → все nleds LED = (r,g,b), в т.ч. при nleds > 120.
static void test_render_solid_modes() {
    const uint8_t modes[] = {AURA_MODE_STATIC, AURA_MODE_BREATHING, AURA_MODE_FLASHING,
                             AURA_MODE_SPECTRUM_CYCLE, AURA_MODE_RAINBOW, 0x06, 0x10, 0x7F, 0xFE};
    const size_t ns[] = {1, LEDS, LEDS + 30};
    for (uint8_t m : modes) {
        AuraChannelState ch = make_channel(m, 0x12, 0x34, 0x56, 5);
        for (size_t n : ns) {
            std::vector<uint8_t> rgb((n + 3) * 3, SENT);
            aura_render_channel(ch, rgb.data(), n);
            for (size_t led = 0; led < n; ++led) {
                TEST_ASSERT_EQUAL_HEX8(0x12, rgb[led * 3 + 0]);
                TEST_ASSERT_EQUAL_HEX8(0x34, rgb[led * 3 + 1]);
                TEST_ASSERT_EQUAL_HEX8(0x56, rgb[led * 3 + 2]);
            }
            for (size_t i = n * 3; i < rgb.size(); ++i) TEST_ASSERT_EQUAL_HEX8(SENT, rgb[i]);
        }
    }
}

// nleds == 0 → ничего не пишется ни в одном режиме.
static void test_render_zero_leds() {
    const uint8_t modes[] = {AURA_MODE_OFF, AURA_MODE_STATIC, AURA_MODE_DIRECT};
    for (uint8_t m : modes) {
        AuraChannelState ch = make_channel(m, 1, 2, 3, 6);
        uint8_t rgb[9];
        std::memset(rgb, SENT, sizeof(rgb));
        aura_render_channel(ch, rgb, 0);
        for (uint8_t v : rgb) TEST_ASSERT_EQUAL_HEX8(SENT, v);
    }
}

// Рендер реального состояния: начальное Static (0,0,64), затем Direct-кадр из OpenRGB.
static void test_render_from_light_state() {
    AuraLightState s;
    std::vector<uint8_t> rgb(LEDS * 3, SENT);
    aura_render_channel(s.channel(0), rgb.data(), LEDS);
    for (size_t led = 0; led < LEDS; ++led) {
        TEST_ASSERT_EQUAL_HEX8(AURA_DEFAULT_COLOR_R, rgb[led * 3 + 0]);
        TEST_ASSERT_EQUAL_HEX8(AURA_DEFAULT_COLOR_G, rgb[led * 3 + 1]);
        TEST_ASSERT_EQUAL_HEX8(AURA_DEFAULT_COLOR_B, rgb[led * 3 + 2]);
    }
    send_openrgb_frame(s, 0, LEDS, 7);
    aura_render_channel(s.channel(0), rgb.data(), LEDS);
    assert_pattern(rgb.data(), 0, LEDS, 7);
}

// ---------- aura_current_scale ----------

// Всё белое, 120 LED = 7200 мА при лимите 3000 → floor(255*3000/7200) = 106.
static void test_scale_all_white_120() {
    std::vector<uint8_t> rgb(LEDS * 3, 255);
    TEST_ASSERT_EQUAL_UINT8(106, aura_current_scale(rgb.data(), LEDS, 3000, 20));
    TEST_ASSERT_EQUAL_UINT8(106, aura_current_scale(rgb.data(), LEDS, AURA_MAX_CURRENT_MA, AURA_LED_MA_PER_COLOR));
}

// Ровно на лимите (50 белых LED = 3000 мА) → 255; чуть выше (3001 мА) → 254.
static void test_scale_at_and_above_limit() {
    std::vector<uint8_t> rgb(51 * 3, 0);
    std::memset(rgb.data(), 255, 50 * 3);
    TEST_ASSERT_EQUAL_UINT8(255, aura_current_scale(rgb.data(), 51, 3000, 20));
    // +13 к сумме: (38250+13)*20/255 = 3001 → floor(765000/3001) = 254.
    rgb[50 * 3] = 13;
    TEST_ASSERT_EQUAL_UINT8(254, aura_current_scale(rgb.data(), 51, 3000, 20));
    // +12: (38262*20)/255 = 3000.94 → est = 3000 (целочисленно) → ещё на лимите → 255.
    rgb[50 * 3] = 12;
    TEST_ASSERT_EQUAL_UINT8(255, aura_current_scale(rgb.data(), 51, 3000, 20));
}

// Ниже лимита и чёрный кадр → 255.
static void test_scale_below_limit_and_black() {
    std::vector<uint8_t> rgb(LEDS * 3, 0);
    TEST_ASSERT_EQUAL_UINT8(255, aura_current_scale(rgb.data(), LEDS, 3000, 20));
    std::memset(rgb.data(), 100, rgb.size());
    // 120*3*100*20/255 = 2823 → 255.
    TEST_ASSERT_EQUAL_UINT8(255, aura_current_scale(rgb.data(), LEDS, 3000, 20));
}

// nleds == 0 → 255 (даже при max_ma == 0).
static void test_scale_zero_leds() {
    uint8_t rgb[3] = {255, 255, 255};
    TEST_ASSERT_EQUAL_UINT8(255, aura_current_scale(rgb, 0, 3000, 20));
    TEST_ASSERT_EQUAL_UINT8(255, aura_current_scale(rgb, 0, 0, 20));
}

// max_ma == 0: чёрный → 255 (est 0 ≤ 0), заметный ток → 0.
static void test_scale_max_ma_zero() {
    std::vector<uint8_t> rgb(LEDS * 3, 0);
    TEST_ASSERT_EQUAL_UINT8(255, aura_current_scale(rgb.data(), LEDS, 0, 20));
    std::memset(rgb.data(), 255, rgb.size());
    TEST_ASSERT_EQUAL_UINT8(0, aura_current_scale(rgb.data(), LEDS, 0, 20));
    // Один байт = 1: est = 20/255 = 0 → по формуле 255.
    std::memset(rgb.data(), 0, rgb.size());
    rgb[0] = 1;
    TEST_ASSERT_EQUAL_UINT8(255, aura_current_scale(rgb.data(), LEDS, 0, 20));
}

// Округление вниз: 7200 мА при лимитах 1000/2000/7199 → 35/70/254.
static void test_scale_rounds_down() {
    std::vector<uint8_t> rgb(LEDS * 3, 255);
    TEST_ASSERT_EQUAL_UINT8(35, aura_current_scale(rgb.data(), LEDS, 1000, 20));   // 35.41
    TEST_ASSERT_EQUAL_UINT8(70, aura_current_scale(rgb.data(), LEDS, 2000, 20));   // 70.83
    TEST_ASSERT_EQUAL_UINT8(254, aura_current_scale(rgb.data(), LEDS, 7199, 20));  // 254.96
    TEST_ASSERT_EQUAL_UINT8(255, aura_current_scale(rgb.data(), LEDS, 7200, 20));
}

// Нет переполнения на больших значениях (нужна 64-битная арифметика).
static void test_scale_no_overflow() {
    // 1 000 000 белых LED: сумма 765e6, ×20 = 15.3e9 > 2^32.
    const size_t n = 1000000;
    std::vector<uint8_t> rgb(n * 3, 255);
    // est = 60e6 мА; 255*3000/60e6 = 0.01 → 0.
    TEST_ASSERT_EQUAL_UINT8(0, aura_current_scale(rgb.data(), n, 3000, 20));
    // Лимит 0xFFFFFFFF: 255 * max_ma > 2^32; est = 60e6 ≤ max → 255.
    TEST_ASSERT_EQUAL_UINT8(255, aura_current_scale(rgb.data(), n, 0xFFFFFFFFu, 20));
    // Огромный ma_per_color: sum*ma = 765e6 * 4e9 ≈ 3e18 (в 64 бита влезает).
    uint8_t expect = ref_scale(rgb.data(), n, 0xFFFFFFFFu, 4000000000u);
    TEST_ASSERT_EQUAL_UINT8(expect, aura_current_scale(rgb.data(), n, 0xFFFFFFFFu, 4000000000u));
    // Лимит чуть ниже est: 255*max_ma переполнил бы 32 бита.
    const uint32_t est = 60000000u;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(255ull * (est - 1) / est),
                            aura_current_scale(rgb.data(), n, est - 1, 20));
}

// Сверка с эталонной формулой на наборе случайных кадров.
static void test_scale_matches_formula() {
    uint32_t x = 12345;
    std::vector<uint8_t> rgb(LEDS * 3);
    const uint32_t limits[] = {0, 1, 500, 3000, 5000, 7199, 7200, 10000};
    for (int iter = 0; iter < 50; ++iter) {
        for (auto& v : rgb) {
            x = x * 1103515245u + 12345u;
            v = static_cast<uint8_t>(x >> 16);
        }
        for (uint32_t lim : limits) {
            TEST_ASSERT_EQUAL_UINT8(ref_scale(rgb.data(), LEDS, lim, 20),
                                    aura_current_scale(rgb.data(), LEDS, lim, 20));
        }
    }
}

// ---------- aura_scale_rgb ----------

// scale 255 ничего не меняет (все значения байта).
static void test_scale_rgb_255_identity() {
    std::vector<uint8_t> rgb(258);
    for (size_t i = 0; i < rgb.size(); ++i) rgb[i] = static_cast<uint8_t>(i);
    std::vector<uint8_t> copy = rgb;
    aura_scale_rgb(rgb.data(), rgb.size() / 3, 255);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(copy.data(), rgb.data(), rgb.size());
}

// scale 0 → всё ноль.
static void test_scale_rgb_zero() {
    std::vector<uint8_t> rgb(LEDS * 3, 255);
    aura_scale_rgb(rgb.data(), LEDS, 0);
    assert_zero(rgb.data(), 0, LEDS);
}

// v * scale / 255 вниз: все значения байта × несколько коэффициентов.
static void test_scale_rgb_rounds_down() {
    const uint8_t scales[] = {1, 2, 64, 106, 127, 128, 200, 254};
    for (uint8_t s : scales) {
        std::vector<uint8_t> rgb(258);
        for (size_t i = 0; i < rgb.size(); ++i) rgb[i] = static_cast<uint8_t>(i);
        aura_scale_rgb(rgb.data(), rgb.size() / 3, s);
        for (size_t i = 0; i < rgb.size(); ++i) {
            unsigned v = static_cast<uint8_t>(i);
            TEST_ASSERT_EQUAL_HEX8(static_cast<uint8_t>(v * s / 255u), rgb[i]);
        }
    }
    // Явные точки: 255*128/255 = 128; 254*128/255 = 127.49 → 127; 1*254/255 → 0.
    uint8_t t[3] = {255, 254, 1};
    aura_scale_rgb(t, 1, 128);
    TEST_ASSERT_EQUAL_HEX8(128, t[0]);
    TEST_ASSERT_EQUAL_HEX8(127, t[1]);
    TEST_ASSERT_EQUAL_HEX8(0, t[2]);
}

// Пишет только nleds*3 байт; nleds == 0 — ничего.
static void test_scale_rgb_bounds() {
    std::vector<uint8_t> rgb(10 * 3, 200);
    aura_scale_rgb(rgb.data(), 0, 100);
    for (uint8_t v : rgb) TEST_ASSERT_EQUAL_HEX8(200, v);
    aura_scale_rgb(rgb.data(), 4, 100);
    for (size_t i = 0; i < 12; ++i) TEST_ASSERT_EQUAL_HEX8(200 * 100 / 255, rgb[i]);
    for (size_t i = 12; i < rgb.size(); ++i) TEST_ASSERT_EQUAL_HEX8(200, rgb[i]);
}

// После лимитирования оценка тока не превышает лимит (связка scale + scale_rgb).
static void test_scale_then_apply_within_limit() {
    std::vector<uint8_t> rgb(LEDS * 3, 255);
    uint8_t k = aura_current_scale(rgb.data(), LEDS, 3000, 20);
    aura_scale_rgb(rgb.data(), LEDS, k);
    uint64_t sum = 0;
    for (uint8_t v : rgb) sum += v;
    TEST_ASSERT_TRUE(sum * 20 / 255 <= 3000);
    TEST_ASSERT_EQUAL_UINT8(255, aura_current_scale(rgb.data(), LEDS, 3000, 20));
}

// ---------- Правка 3.2: 30 LED от USB, лимит 400 мА (через параметры, не через config) ----------

namespace {

// Оценка тока по формуле контракта (64-бит).
uint64_t est_ma(const uint8_t* rgb, size_t nleds, uint32_t ma_per_color) {
    uint64_t sum = 0;
    for (size_t i = 0; i < nleds * 3; ++i) sum += rgb[i];
    return sum * ma_per_color / 255;
}

// Радуга: полный круг hue на n LED, насыщенность и яркость максимальные (целочисленный HSV→RGB).
void make_rainbow(uint8_t* rgb, size_t n) {
    for (size_t i = 0; i < n; ++i) {
        unsigned h = static_cast<unsigned>(i * 1536 / n);  // 6 секторов по 256
        unsigned sector = h / 256, f = h % 256;
        uint8_t up = static_cast<uint8_t>(f), down = static_cast<uint8_t>(255 - f);
        uint8_t r = 0, g = 0, b = 0;
        switch (sector) {
            case 0: r = 255; g = up; break;
            case 1: r = down; g = 255; break;
            case 2: g = 255; b = up; break;
            case 3: g = down; b = 255; break;
            case 4: r = up; b = 255; break;
            default: r = 255; b = down; break;
        }
        rgb[i * 3 + 0] = r;
        rgb[i * 3 + 1] = g;
        rgb[i * 3 + 2] = b;
    }
}

}  // namespace

// 30 белых LED, 400 мА: est = 1800 → scale = floor(255*400/1800) = 56; после масштаба ≤ 400.
static void test_usb400_white_30() {
    std::vector<uint8_t> rgb(30 * 3, 255);
    TEST_ASSERT_EQUAL_UINT64(1800, est_ma(rgb.data(), 30, 20));
    uint8_t k = aura_current_scale(rgb.data(), 30, 400, 20);
    TEST_ASSERT_EQUAL_UINT8(56, k);
    aura_scale_rgb(rgb.data(), 30, k);
    for (uint8_t v : rgb) TEST_ASSERT_EQUAL_HEX8(56, v);  // 255*56/255
    TEST_ASSERT_TRUE(est_ma(rgb.data(), 30, 20) <= 400);
    TEST_ASSERT_EQUAL_UINT8(255, aura_current_scale(rgb.data(), 30, 400, 20));
}

// 30 LED чистый красный: est = 600 → scale = floor(255*400/600) = 170; после масштаба ≤ 400.
static void test_usb400_red_30() {
    std::vector<uint8_t> rgb(30 * 3, 0);
    for (size_t i = 0; i < 30; ++i) rgb[i * 3] = 255;
    TEST_ASSERT_EQUAL_UINT64(600, est_ma(rgb.data(), 30, 20));
    uint8_t k = aura_current_scale(rgb.data(), 30, 400, 20);
    TEST_ASSERT_EQUAL_UINT8(170, k);
    aura_scale_rgb(rgb.data(), 30, k);
    for (size_t i = 0; i < 30; ++i) {
        TEST_ASSERT_EQUAL_HEX8(170, rgb[i * 3]);
        TEST_ASSERT_EQUAL_HEX8(0, rgb[i * 3 + 1]);
        TEST_ASSERT_EQUAL_HEX8(0, rgb[i * 3 + 2]);
    }
    TEST_ASSERT_TRUE(est_ma(rgb.data(), 30, 20) <= 400);
}

// 30 LED радуга (полный круг hue): scale совпадает с эталоном формулы, после масштаба ≤ 400.
static void test_usb400_rainbow_30() {
    std::vector<uint8_t> rgb(30 * 3);
    make_rainbow(rgb.data(), 30);
    uint64_t est = est_ma(rgb.data(), 30, 20);
    TEST_ASSERT_TRUE(est > 400);  // без лимита радуга превышает 400 мА
    uint8_t expect = static_cast<uint8_t>(255ull * 400 / est);
    uint8_t k = aura_current_scale(rgb.data(), 30, 400, 20);
    TEST_ASSERT_EQUAL_UINT8(expect, k);
    TEST_ASSERT_EQUAL_UINT8(ref_scale(rgb.data(), 30, 400, 20), k);
    std::vector<uint8_t> orig = rgb;
    aura_scale_rgb(rgb.data(), 30, k);
    for (size_t i = 0; i < rgb.size(); ++i)
        TEST_ASSERT_EQUAL_HEX8(static_cast<uint8_t>(orig[i] * k / 255u), rgb[i]);
    TEST_ASSERT_TRUE(est_ma(rgb.data(), 30, 20) <= 400);
}

// Конвейер main.cpp на 30 LED: яркость (255) → лимит 400 → ток ≤ 400 для белого/красного/радуги.
static void test_usb400_pipeline_within_limit() {
    for (int kind = 0; kind < 3; ++kind) {
        std::vector<uint8_t> rgb(30 * 3, 0);
        if (kind == 0) std::memset(rgb.data(), 255, rgb.size());
        if (kind == 1) for (size_t i = 0; i < 30; ++i) rgb[i * 3] = 255;
        if (kind == 2) make_rainbow(rgb.data(), 30);
        aura_scale_rgb(rgb.data(), 30, 255);
        aura_scale_rgb(rgb.data(), 30, aura_current_scale(rgb.data(), 30, 400, 20));
        TEST_ASSERT_TRUE(est_ma(rgb.data(), 30, 20) <= 400);
    }
}

// ---------- Правка 3.3: длина реальной ленты ----------

// AURA_STRIP_LEDS по умолчанию = AURA_LEDS_PER_CHANNEL и лежит в 1..LEDS_PER_CHANNEL.
static void test_strip_leds_default() {
    TEST_ASSERT_EQUAL(AURA_LEDS_PER_CHANNEL, AURA_STRIP_LEDS);
    TEST_ASSERT_TRUE(AURA_STRIP_LEDS >= 1);
    TEST_ASSERT_TRUE(AURA_STRIP_LEDS <= AURA_LEDS_PER_CHANNEL);
}

// Кадр Armoury Crate: 90 белых LED в канале, лента 30 LED, лимит 400 мА.
// Рендер на 30 LED берёт ровно первые 30 LED frame; ток по 30 LED → scale 56, по 90 → 18.
static void test_strip30_armoury_frame_90_white() {
    AuraLightState s;
    uint8_t pkt[AURA_REPORT_SIZE];
    // 90 LED белых: пакеты по 20, apply в последнем.
    for (size_t off = 0; off < 90; off += 20) {
        size_t cnt = 90 - off < 20 ? 90 - off : 20;
        make_direct_simple(pkt, 0, off, static_cast<uint8_t>(cnt), off + cnt >= 90, 0);
        std::memset(pkt + 4, 255, AURA_REPORT_SIZE - 4);
        s.onDirect(pkt);
    }
    const AuraChannelState& c = s.channel(0);
    TEST_ASSERT_EQUAL_UINT16(90, c.frame_len);

    // Рендер в буфер на 30 LED: ровно первые 30 LED frame, за буфер не пишет.
    std::vector<uint8_t> rgb(32 * 3, SENT);
    aura_render_channel(c, rgb.data(), 30);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(c.frame, rgb.data(), 30 * 3);
    for (size_t i = 30 * 3; i < rgb.size(); ++i) TEST_ASSERT_EQUAL_HEX8(SENT, rgb[i]);

    // Ток по 30 LED (как в main.cpp): est 1800 → 56.
    TEST_ASSERT_EQUAL_UINT8(56, aura_current_scale(rgb.data(), 30, 400, 20));

    // Для сравнения: по 90 LED est 5400 → floor(255*400/5400) = 18.
    std::vector<uint8_t> rgb90(90 * 3);
    aura_render_channel(c, rgb90.data(), 90);
    TEST_ASSERT_EQUAL_UINT8(18, aura_current_scale(rgb90.data(), 90, 400, 20));

    // После масштабирования 30 LED ток ≤ 400.
    aura_scale_rgb(rgb.data(), 30, 56);
    TEST_ASSERT_TRUE(est_ma(rgb.data(), 30, 20) <= 400);
}

// Рендер на 30 LED с узором: первые 30 LED frame, независимо от того, что дальше в кадре.
static void test_strip30_render_takes_prefix() {
    AuraLightState s;
    send_openrgb_frame(s, 1, LEDS, 501);
    std::vector<uint8_t> rgb(31 * 3, SENT);
    aura_render_channel(s.channel(1), rgb.data(), 30);
    assert_pattern(rgb.data(), 0, 30, 501);
    for (size_t i = 30 * 3; i < rgb.size(); ++i) TEST_ASSERT_EQUAL_HEX8(SENT, rgb[i]);
}

// ---------- Правка 3.4: несколько каналов с разной длиной и током ----------

namespace {

// Эталон aura_current_scale_multi по разделу 20: деление на 255 в каждом канале, затем сумма (64 бита).
uint8_t ref_scale_multi(const uint8_t* const* rgb, const size_t* nleds, const uint32_t* ma,
                        size_t nch, uint32_t max_ma) {
    uint64_t est = 0;
    bool any = false;
    for (size_t c = 0; c < nch; ++c) {
        if (nleds[c] == 0) continue;
        any = true;
        uint64_t sum = 0;
        for (size_t i = 0; i < nleds[c] * 3; ++i) sum += rgb[c][i];
        est += sum * ma[c] / 255;
    }
    if (!any) return 255;
    if (est <= max_ma) return 255;
    return static_cast<uint8_t>(255ull * max_ma / est);
}

// Профиль molex4 (через параметры): длины и ток каналов.
const size_t MOLEX_LEN[4] = {30, 48, 48, 16};
const uint32_t MOLEX_MA[4] = {20, 13, 13, 13};

}  // namespace

// config.h: списки длин и токов по умолчанию — все элементы равны одиночным значениям.
static void test_cfg34_lists_default() {
    constexpr unsigned lens[] = AURA_STRIP_LEDS_LIST;
    constexpr unsigned mas[] = AURA_LED_MA_PER_COLOR_LIST;
    TEST_ASSERT_EQUAL(4, sizeof(lens) / sizeof(lens[0]));
    TEST_ASSERT_EQUAL(4, sizeof(mas) / sizeof(mas[0]));
    TEST_ASSERT_TRUE(AURA_PHYSICAL_CHANNELS <= sizeof(lens) / sizeof(lens[0]));
    for (size_t i = 0; i < 4; ++i) {
        TEST_ASSERT_EQUAL(AURA_STRIP_LEDS, lens[i]);
        TEST_ASSERT_EQUAL(AURA_LED_MA_PER_COLOR, mas[i]);
        TEST_ASSERT_TRUE(lens[i] >= 1 && lens[i] <= AURA_LEDS_PER_CHANNEL);
    }
}

// nch == 0 → 255; все nleds == 0 → 255 (даже при лимите 0).
static void test_multi_empty() {
    uint8_t buf[6] = {255, 255, 255, 255, 255, 255};
    const uint8_t* rgb[2] = {buf, buf};
    size_t n0[2] = {0, 0};
    uint32_t ma[2] = {20, 13};
    TEST_ASSERT_EQUAL_UINT8(255, aura_current_scale_multi(rgb, n0, ma, 0, 3000));
    TEST_ASSERT_EQUAL_UINT8(255, aura_current_scale_multi(rgb, n0, ma, 0, 0));
    TEST_ASSERT_EQUAL_UINT8(255, aura_current_scale_multi(rgb, n0, ma, 2, 3000));
    TEST_ASSERT_EQUAL_UINT8(255, aura_current_scale_multi(rgb, n0, ma, 2, 0));
}

// nch == 1 совпадает с aura_current_scale на случайных кадрах и разных лимитах/токах.
static void test_multi_single_matches_scale() {
    uint32_t x = 777;
    std::vector<uint8_t> buf(LEDS * 3);
    const uint32_t limits[] = {0, 1, 400, 3000, 7199, 7200, 100000};
    const uint32_t mas[] = {1, 13, 20, 60};
    const size_t lens[] = {1, 16, 30, LEDS};
    for (int iter = 0; iter < 20; ++iter) {
        for (auto& v : buf) {
            x = x * 1103515245u + 12345u;
            v = static_cast<uint8_t>(x >> 16);
        }
        const uint8_t* rgb[1] = {buf.data()};
        for (size_t n : lens)
            for (uint32_t m : mas)
                for (uint32_t lim : limits) {
                    size_t nl[1] = {n};
                    uint32_t ma[1] = {m};
                    TEST_ASSERT_EQUAL_UINT8(aura_current_scale(buf.data(), n, lim, m),
                                            aura_current_scale_multi(rgb, nl, ma, 1, lim));
                }
    }
}

// Деление на 255 — по каждому каналу отдельно: 2 канала с суммой 25 при 20 мА дают est = 1 + 1 = 2
// (а не 50*20/255 = 3). При лимите 2 → 255, при лимите 1 → floor(255*1/2) = 127.
static void test_multi_per_channel_division() {
    uint8_t a[3] = {25, 0, 0}, b[3] = {0, 25, 0};
    const uint8_t* rgb[2] = {a, b};
    size_t nl[2] = {1, 1};
    uint32_t ma[2] = {20, 20};
    TEST_ASSERT_EQUAL_UINT8(255, aura_current_scale_multi(rgb, nl, ma, 2, 2));
    TEST_ASSERT_EQUAL_UINT8(127, aura_current_scale_multi(rgb, nl, ma, 2, 1));
}

// Ровно на лимите → 255; чуть выше → floor.
static void test_multi_at_and_above_limit() {
    // Канал 0: 30 белых @20 = 1800; канал 1: 48 белых @13 = 48*3*255*13/255 = 1872. Итого 3672.
    std::vector<uint8_t> c0(30 * 3, 255), c1(48 * 3, 255);
    const uint8_t* rgb[2] = {c0.data(), c1.data()};
    size_t nl[2] = {30, 48};
    uint32_t ma[2] = {20, 13};
    TEST_ASSERT_EQUAL_UINT8(255, aura_current_scale_multi(rgb, nl, ma, 2, 3672));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(255ull * 3671 / 3672),
                            aura_current_scale_multi(rgb, nl, ma, 2, 3671));  // 254
    TEST_ASSERT_EQUAL_UINT8(254, aura_current_scale_multi(rgb, nl, ma, 2, 3671));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(255ull * 1000 / 3672),
                            aura_current_scale_multi(rgb, nl, ma, 2, 1000));  // 69
}

// Канал с nleds == 0 не вносит вклад; сверка с эталоном на случайных кадрах (4 канала).
static void test_multi_matches_formula() {
    uint32_t x = 4242;
    std::vector<uint8_t> bufs[4];
    for (auto& b : bufs) b.resize(LEDS * 3);
    const uint32_t limits[] = {0, 400, 2000, 5000, 20000};
    const size_t lens_set[3][4] = {{30, 48, 48, 16}, {120, 0, 120, 1}, {0, 0, 0, 7}};
    for (int iter = 0; iter < 30; ++iter) {
        for (auto& b : bufs)
            for (auto& v : b) {
                x = x * 1103515245u + 12345u;
                v = static_cast<uint8_t>(x >> 16);
            }
        const uint8_t* rgb[4] = {bufs[0].data(), bufs[1].data(), bufs[2].data(), bufs[3].data()};
        for (const auto& lens : lens_set) {
            size_t nl[4] = {lens[0], lens[1], lens[2], lens[3]};
            for (uint32_t lim : limits)
                TEST_ASSERT_EQUAL_UINT8(ref_scale_multi(rgb, nl, MOLEX_MA, 4, lim),
                                        aura_current_scale_multi(rgb, nl, MOLEX_MA, 4, lim));
        }
    }
}

// Нет переполнения: большие nleds и ma_per_color, лимит 0xFFFFFFFF.
static void test_multi_no_overflow() {
    const size_t n = 1000000;
    std::vector<uint8_t> big(n * 3, 255);
    const uint8_t* rgb[2] = {big.data(), big.data()};
    size_t nl[2] = {n, n};
    uint32_t ma[2] = {20, 4000000000u};
    // Канал 0: 60e6 мА; канал 1: 765e6*4e9/255 = 1.2e16 мА.
    uint8_t expect = ref_scale_multi(rgb, nl, ma, 2, 0xFFFFFFFFu);
    TEST_ASSERT_EQUAL_UINT8(expect, aura_current_scale_multi(rgb, nl, ma, 2, 0xFFFFFFFFu));
    uint32_t ma2[2] = {20, 20};  // est = 120e6
    TEST_ASSERT_EQUAL_UINT8(255, aura_current_scale_multi(rgb, nl, ma2, 2, 0xFFFFFFFFu));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(255ull * 119999999u / 120000000u),
                            aura_current_scale_multi(rgb, nl, ma2, 2, 119999999u));  // 254
}

// Функция не пишет в rgb.
static void test_multi_does_not_modify() {
    std::vector<uint8_t> c0(30 * 3), c1(48 * 3);
    for (size_t i = 0; i < c0.size(); ++i) c0[i] = static_cast<uint8_t>(i * 7);
    for (size_t i = 0; i < c1.size(); ++i) c1[i] = static_cast<uint8_t>(i * 11 + 3);
    std::vector<uint8_t> k0 = c0, k1 = c1;
    const uint8_t* rgb[2] = {c0.data(), c1.data()};
    size_t nl[2] = {30, 48};
    uint32_t ma[2] = {20, 13};
    aura_current_scale_multi(rgb, nl, ma, 2, 100);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(k0.data(), c0.data(), c0.size());
    TEST_ASSERT_EQUAL_HEX8_ARRAY(k1.data(), c1.data(), c1.size());
}

// Сценарий molex4: всё белое → est 6168 → scale floor(255*5000/6168) = 206; после масштабирования ≤ 5000.
static void test_molex4_all_white() {
    std::vector<uint8_t> bufs[4];
    for (size_t c = 0; c < 4; ++c) bufs[c].assign(MOLEX_LEN[c] * 3, 255);
    const uint8_t* rgb[4] = {bufs[0].data(), bufs[1].data(), bufs[2].data(), bufs[3].data()};
    uint64_t est = 0;
    for (size_t c = 0; c < 4; ++c) est += est_ma(bufs[c].data(), MOLEX_LEN[c], MOLEX_MA[c]);
    TEST_ASSERT_EQUAL_UINT64(6168, est);  // 1800 + 1872 + 1872 + 624
    uint8_t k = aura_current_scale_multi(rgb, MOLEX_LEN, MOLEX_MA, 4, 5000);
    TEST_ASSERT_EQUAL_UINT8(206, k);
    for (size_t c = 0; c < 4; ++c) aura_scale_rgb(bufs[c].data(), MOLEX_LEN[c], k);
    uint64_t after = 0;
    for (size_t c = 0; c < 4; ++c) after += est_ma(bufs[c].data(), MOLEX_LEN[c], MOLEX_MA[c]);
    TEST_ASSERT_TRUE(after <= 5000);
    TEST_ASSERT_EQUAL_UINT8(255, aura_current_scale_multi(rgb, MOLEX_LEN, MOLEX_MA, 4, 5000));
}

// Сценарий molex4: белая только лента (канал 0), вентиляторы чёрные → 1800 ≤ 5000 → 255.
static void test_molex4_only_strip_white() {
    std::vector<uint8_t> bufs[4];
    for (size_t c = 0; c < 4; ++c) bufs[c].assign(MOLEX_LEN[c] * 3, c == 0 ? 255 : 0);
    const uint8_t* rgb[4] = {bufs[0].data(), bufs[1].data(), bufs[2].data(), bufs[3].data()};
    TEST_ASSERT_EQUAL_UINT8(255, aura_current_scale_multi(rgb, MOLEX_LEN, MOLEX_MA, 4, 5000));
}

void run_render_tests() {
    RUN_TEST(test_cfg34_lists_default);
    RUN_TEST(test_multi_empty);
    RUN_TEST(test_multi_single_matches_scale);
    RUN_TEST(test_multi_per_channel_division);
    RUN_TEST(test_multi_at_and_above_limit);
    RUN_TEST(test_multi_matches_formula);
    RUN_TEST(test_multi_no_overflow);
    RUN_TEST(test_multi_does_not_modify);
    RUN_TEST(test_molex4_all_white);
    RUN_TEST(test_molex4_only_strip_white);
    RUN_TEST(test_strip_leds_default);
    RUN_TEST(test_strip30_armoury_frame_90_white);
    RUN_TEST(test_strip30_render_takes_prefix);
    RUN_TEST(test_usb400_white_30);
    RUN_TEST(test_usb400_red_30);
    RUN_TEST(test_usb400_rainbow_30);
    RUN_TEST(test_usb400_pipeline_within_limit);
    RUN_TEST(test_render_off_black);
    RUN_TEST(test_render_direct_frame);
    RUN_TEST(test_render_direct_short);
    RUN_TEST(test_render_direct_tail_black);
    RUN_TEST(test_render_solid_modes);
    RUN_TEST(test_render_zero_leds);
    RUN_TEST(test_render_from_light_state);
    RUN_TEST(test_scale_all_white_120);
    RUN_TEST(test_scale_at_and_above_limit);
    RUN_TEST(test_scale_below_limit_and_black);
    RUN_TEST(test_scale_zero_leds);
    RUN_TEST(test_scale_max_ma_zero);
    RUN_TEST(test_scale_rounds_down);
    RUN_TEST(test_scale_no_overflow);
    RUN_TEST(test_scale_matches_formula);
    RUN_TEST(test_scale_rgb_255_identity);
    RUN_TEST(test_scale_rgb_zero);
    RUN_TEST(test_scale_rgb_rounds_down);
    RUN_TEST(test_scale_rgb_bounds);
    RUN_TEST(test_scale_then_apply_within_limit);
}
