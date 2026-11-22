// AuraLightState (этап 3, раздел 10 контракта) и константы раздела 8.
#include <unity.h>
#include <cstdint>
#include <cstddef>
#include <cstring>

#include "config.h"
#include "aura_light.h"
#include "light_helpers.h"
#include "test_groups.h"

using namespace lh;

// ---------- config.h, раздел 8 ----------

// Значения по умолчанию новых констант.
static void test_cfg3_defaults() {
    TEST_ASSERT_EQUAL(20, AURA_DIRECT_LEDS_PER_PACKET);
    TEST_ASSERT_EQUAL(1, AURA_DEFAULT_MODE);
    TEST_ASSERT_EQUAL(0, AURA_DEFAULT_COLOR_R);
    TEST_ASSERT_EQUAL(0, AURA_DEFAULT_COLOR_G);
    TEST_ASSERT_EQUAL(64, AURA_DEFAULT_COLOR_B);
    TEST_ASSERT_EQUAL(255, AURA_BRIGHTNESS);
    TEST_ASSERT_EQUAL(20, AURA_LED_MA_PER_COLOR);
    TEST_ASSERT_EQUAL(128, AURA_STATUS_LED_BRIGHTNESS);  // правка 3.1: было 64
    TEST_ASSERT_EQUAL(300, AURA_LED_RESET_US);
}

// Readback по умолчанию выключен (каталог test_readback проверяет его при =1).
static void test_cfg3_readback_default_off() {
#if AURA_DEBUG_READBACK == 0
    TEST_ASSERT_EQUAL(0, AURA_DEBUG_READBACK);
#else
    TEST_IGNORE_MESSAGE("AURA_DEBUG_READBACK != 0: default value check skipped");
#endif
}

// Значения enum режимов.
static void test_light_mode_enum() {
    TEST_ASSERT_EQUAL_HEX8(0, AURA_MODE_OFF);
    TEST_ASSERT_EQUAL_HEX8(1, AURA_MODE_STATIC);
    TEST_ASSERT_EQUAL_HEX8(2, AURA_MODE_BREATHING);
    TEST_ASSERT_EQUAL_HEX8(3, AURA_MODE_FLASHING);
    TEST_ASSERT_EQUAL_HEX8(4, AURA_MODE_SPECTRUM_CYCLE);
    TEST_ASSERT_EQUAL_HEX8(5, AURA_MODE_RAINBOW);
    TEST_ASSERT_EQUAL_HEX8(0xFF, AURA_MODE_DIRECT);
}

// ---------- AuraLightState ----------

// Начальное состояние всех каналов; dirty == true один раз.
static void test_light_initial_state() {
    AuraLightState s;
    for (uint8_t i = 0; i < AURA_TOTAL_CHANNELS; ++i) {
        const AuraChannelState& c = s.channel(i);
        TEST_ASSERT_EQUAL_HEX8(AURA_DEFAULT_MODE, c.mode);
        TEST_ASSERT_EQUAL_HEX8(AURA_DEFAULT_COLOR_R, c.r);
        TEST_ASSERT_EQUAL_HEX8(AURA_DEFAULT_COLOR_G, c.g);
        TEST_ASSERT_EQUAL_HEX8(AURA_DEFAULT_COLOR_B, c.b);
        assert_zero(c.direct, 0, LEDS);
        assert_zero(c.frame, 0, LEDS);
        TEST_ASSERT_EQUAL_UINT16(0, c.frame_len);
        TEST_ASSERT_EQUAL_UINT16(0, c.pending_len);
        TEST_ASSERT_EQUAL_UINT32(0, c.frames);
        TEST_ASSERT_EQUAL_HEX8(0, c.speed_effect);
        TEST_ASSERT_EQUAL_HEX8(0, c.speed);
    }
    TEST_ASSERT_TRUE(s.consumeDirty());
    TEST_ASSERT_FALSE(s.consumeDirty());
}

// Кадр как в OpenRGB: 120 LED = 6 пакетов по 20, apply в последнем.
// До apply: frame/mode/dirty не меняются, direct и pending_len растут. После: всё по контракту.
static void test_light_openrgb_frame() {
    AuraLightState s;
    s.consumeDirty();
    uint8_t pkt[AURA_REPORT_SIZE];
    for (size_t p = 0; p < 5; ++p) {
        make_direct_simple(pkt, 0, p * 20, 20, false, 1);
        s.onDirect(pkt);
        const AuraChannelState& c = s.channel(0);
        TEST_ASSERT_EQUAL_UINT16((p + 1) * 20, c.pending_len);
        assert_pattern(c.direct, 0, (p + 1) * 20, 1);
        assert_zero(c.direct, (p + 1) * 20, LEDS);
        assert_zero(c.frame, 0, LEDS);
        TEST_ASSERT_EQUAL_HEX8(AURA_DEFAULT_MODE, c.mode);
        TEST_ASSERT_EQUAL_UINT16(0, c.frame_len);
        TEST_ASSERT_EQUAL_UINT32(0, c.frames);
        TEST_ASSERT_FALSE(s.consumeDirty());
    }
    make_direct_simple(pkt, 0, 100, 20, true, 1);
    s.onDirect(pkt);
    const AuraChannelState& c = s.channel(0);
    assert_pattern(c.frame, 0, LEDS, 1);
    assert_pattern(c.direct, 0, LEDS, 1);  // direct после apply не очищается
    TEST_ASSERT_EQUAL_UINT16(LEDS, c.frame_len);
    TEST_ASSERT_EQUAL_UINT16(0, c.pending_len);
    TEST_ASSERT_EQUAL_UINT32(1, c.frames);
    TEST_ASSERT_EQUAL_HEX8(AURA_MODE_DIRECT, c.mode);
    // Цвет эффекта apply не трогает.
    TEST_ASSERT_EQUAL_HEX8(AURA_DEFAULT_COLOR_B, c.b);
    TEST_ASSERT_TRUE(s.consumeDirty());
    TEST_ASSERT_FALSE(s.consumeDirty());
}

// Несколько кадров подряд: frames считает каждый, frame — последний.
static void test_light_multiple_frames() {
    AuraLightState s;
    for (uint32_t f = 0; f < 10; ++f) {
        send_openrgb_frame(s, 0, LEDS, 100 + f);
        TEST_ASSERT_TRUE(s.consumeDirty());
    }
    const AuraChannelState& c = s.channel(0);
    TEST_ASSERT_EQUAL_UINT32(10, c.frames);
    assert_pattern(c.frame, 0, LEDS, 109);
}

// Без apply кадр не применяется: после готового кадра A пакеты B без apply меняют только direct/pending_len.
static void test_light_no_apply_keeps_frame() {
    AuraLightState s;
    send_openrgb_frame(s, 0, LEDS, 7);
    s.consumeDirty();
    uint8_t pkt[AURA_REPORT_SIZE];
    for (size_t off = 0; off < LEDS; off += 20) {
        make_direct_simple(pkt, 0, off, 20, false, 8);
        s.onDirect(pkt);
    }
    const AuraChannelState& c = s.channel(0);
    assert_pattern(c.frame, 0, LEDS, 7);
    assert_pattern(c.direct, 0, LEDS, 8);
    TEST_ASSERT_EQUAL_UINT16(LEDS, c.frame_len);
    TEST_ASSERT_EQUAL_UINT16(LEDS, c.pending_len);
    TEST_ASSERT_EQUAL_UINT32(1, c.frames);
    TEST_ASSERT_EQUAL_HEX8(AURA_MODE_DIRECT, c.mode);
    TEST_ASSERT_FALSE(s.consumeDirty());

    // Из Static пакеты без apply тоже не переключают режим.
    AuraLightState s2;
    s2.consumeDirty();
    make_direct_simple(pkt, 1, 0, 20, false, 9);
    s2.onDirect(pkt);
    TEST_ASSERT_EQUAL_HEX8(AURA_DEFAULT_MODE, s2.channel(1).mode);
    TEST_ASSERT_FALSE(s2.consumeDirty());
}

// Пакеты в произвольном порядке смещений, apply в последнем отправленном.
static void test_light_out_of_order_offsets() {
    AuraLightState s;
    const size_t order[] = {100, 0, 60, 20, 80, 40};
    uint8_t pkt[AURA_REPORT_SIZE];
    for (size_t i = 0; i < 6; ++i) {
        make_direct_simple(pkt, 2, order[i], 20, i == 5, 21);
        s.onDirect(pkt);
    }
    const AuraChannelState& c = s.channel(2);
    assert_pattern(c.frame, 0, LEDS, 21);
    TEST_ASSERT_EQUAL_UINT16(LEDS, c.frame_len);
    TEST_ASSERT_EQUAL_UINT32(1, c.frames);
    TEST_ASSERT_EQUAL_HEX8(AURA_MODE_DIRECT, c.mode);
}

// Перекрывающиеся пакеты: последний записанный побеждает.
static void test_light_overlapping_packets() {
    AuraLightState s;
    uint8_t pkt[AURA_REPORT_SIZE];
    make_direct_simple(pkt, 0, 0, 20, false, 31);
    s.onDirect(pkt);
    make_direct_simple(pkt, 0, 10, 20, true, 32);
    s.onDirect(pkt);
    const AuraChannelState& c = s.channel(0);
    assert_pattern(c.frame, 0, 10, 31);
    assert_pattern(c.frame, 10, 30, 32);
    assert_zero(c.frame, 30, LEDS);
    TEST_ASSERT_EQUAL_UINT16(30, c.frame_len);
}

// count > 20 обрезается до 20: LED 20.. не пишутся, pending_len = base + 20.
static void test_light_count_clamped() {
    const uint8_t counts[] = {21, 30, 0xFF};
    for (uint8_t cnt : counts) {
        AuraLightState s;
        uint8_t pkt[AURA_REPORT_SIZE];
        make_direct_simple(pkt, 0, 40, cnt, false, 41);
        s.onDirect(pkt);
        const AuraChannelState& c = s.channel(0);
        assert_zero(c.direct, 0, 40);
        assert_pattern(c.direct, 40, 60, 41);
        assert_zero(c.direct, 60, LEDS);
        TEST_ASSERT_EQUAL_UINT16(60, c.pending_len);
    }
}

// LED за пределами 120 отбрасываются; нет записи за буфер direct (frame того же канала и соседние каналы целы).
static void test_light_beyond_leds_dropped() {
    AuraLightState s;
    Snapshot before;
    uint8_t pkt[AURA_REPORT_SIZE];
    // Смещение 110, 20 LED: пишутся только 110..119.
    make_direct_simple(pkt, 0, 110, 20, false, 51);
    s.onDirect(pkt);
    take(s, before);
    const AuraChannelState& c0 = s.channel(0);
    assert_zero(c0.direct, 0, 110);
    assert_pattern(c0.direct, 110, LEDS, 51);
    assert_zero(c0.frame, 0, LEDS);
    TEST_ASSERT_EQUAL_UINT16(LEDS, c0.pending_len);
    TEST_ASSERT_EQUAL_UINT16(0, c0.frame_len);
    TEST_ASSERT_EQUAL_UINT32(0, c0.frames);
    for (uint8_t i = 1; i < AURA_TOTAL_CHANNELS; ++i) {
        assert_zero(s.channel(i).direct, 0, LEDS);
        assert_zero(s.channel(i).frame, 0, LEDS);
        TEST_ASSERT_EQUAL_UINT16(0, s.channel(i).pending_len);
    }

    // Смещение 255 (последний байт), 20 LED: всё за буфером, direct не меняется, pending_len = LEDS.
    AuraLightState s2;
    make_direct_simple(pkt, 1, 255, 20, false, 52);
    s2.onDirect(pkt);
    assert_zero(s2.channel(1).direct, 0, LEDS);
    assert_zero(s2.channel(1).frame, 0, LEDS);
    TEST_ASSERT_EQUAL_UINT16(LEDS, s2.channel(1).pending_len);
    // Соседи — канал 0 и 2 — не тронуты.
    assert_zero(s2.channel(0).frame, 0, LEDS);
    assert_zero(s2.channel(2).direct, 0, LEDS);
    TEST_ASSERT_EQUAL_HEX8(AURA_DEFAULT_MODE, s2.channel(2).mode);
    TEST_ASSERT_EQUAL_HEX8(AURA_DEFAULT_COLOR_B, s2.channel(2).b);

    // Последний канал, запись в самый конец: следующих полей/каналов нет, проверяем свои поля.
    AuraLightState s3;
    const uint8_t last = AURA_TOTAL_CHANNELS - 1;
    make_direct_simple(pkt, last, 115, 20, true, 53);
    s3.onDirect(pkt);
    const AuraChannelState& cl = s3.channel(last);
    assert_pattern(cl.frame, 115, LEDS, 53);
    TEST_ASSERT_EQUAL_UINT16(LEDS, cl.frame_len);
    TEST_ASSERT_EQUAL_UINT16(0, cl.pending_len);
    TEST_ASSERT_EQUAL_UINT32(1, cl.frames);
}

// Флаг 0x10: смещение + 256 → при LEDS=120 всё за буфером; direct не меняется.
static void test_light_offset_overflow_flag() {
    AuraLightState s;
    s.consumeDirty();
    uint8_t pkt[AURA_REPORT_SIZE];
    make_direct(pkt, 0x10 | 0, 0, 20, 61, 0);
    s.onDirect(pkt);
    const AuraChannelState& c = s.channel(0);
    assert_zero(c.direct, 0, LEDS);
    TEST_ASSERT_EQUAL_UINT16(LEDS, c.pending_len);  // min(256 + 20, LEDS)
    TEST_ASSERT_FALSE(s.consumeDirty());

    // С apply: кадр применяется (frame = direct = нули), frame_len = LEDS, mode = Direct.
    make_direct(pkt, 0x80 | 0x10 | 0, 0, 20, 62, 0);
    s.onDirect(pkt);
    assert_zero(c.direct, 0, LEDS);
    assert_zero(c.frame, 0, LEDS);
    TEST_ASSERT_EQUAL_UINT16(LEDS, c.frame_len);
    TEST_ASSERT_EQUAL_UINT32(1, c.frames);
    TEST_ASSERT_EQUAL_HEX8(AURA_MODE_DIRECT, c.mode);
    TEST_ASSERT_TRUE(s.consumeDirty());

    // Сравнение: без флага то же смещение 0 записало бы LED 0..19.
    AuraLightState s2;
    make_direct(pkt, 0, 0, 20, 63, 0);
    s2.onDirect(pkt);
    assert_pattern(s2.channel(0).direct, 0, 20, 63);
}

// Канал >= TOTAL (биты 0..3 = 5..15) игнорируется целиком, с любыми флагами (0x10, 0x80).
static void test_light_channel_out_of_range_direct() {
    AuraLightState s;
    send_openrgb_frame(s, 0, LEDS, 71);
    s.consumeDirty();
    Snapshot before;
    take(s, before);
    uint8_t pkt[AURA_REPORT_SIZE];
    const uint8_t flags[] = {0x00, 0x80, 0x10, 0x90};
    for (unsigned ch = AURA_TOTAL_CHANNELS; ch <= 0x0F; ++ch) {
        for (uint8_t f : flags) {
            make_direct(pkt, static_cast<uint8_t>(f | ch), 0, 20, 72, 0);
            s.onDirect(pkt);
            assert_same(s, before);
            TEST_ASSERT_FALSE(s.consumeDirty());
        }
    }
}

// Канал логотипа (4) — валидный для Direct: 0x84 применяет кадр в канал 4, остальные не тронуты.
static void test_light_logo_channel_direct() {
    TEST_ASSERT_TRUE(AURA_LOGO_CHANNEL < AURA_TOTAL_CHANNELS);
    AuraLightState s;
    s.consumeDirty();
    uint8_t pkt[AURA_REPORT_SIZE];
    make_direct(pkt, 0x84, 0, 1, 75, 0);  // 1 LED, apply, канал 4
    s.onDirect(pkt);
    const AuraChannelState& c = s.channel(4);
    assert_pattern(c.frame, 0, 1, 75);
    assert_zero(c.frame, 1, LEDS);
    TEST_ASSERT_EQUAL_UINT16(1, c.frame_len);
    TEST_ASSERT_EQUAL_UINT32(1, c.frames);
    TEST_ASSERT_EQUAL_HEX8(AURA_MODE_DIRECT, c.mode);
    TEST_ASSERT_TRUE(s.consumeDirty());
    for (uint8_t i = 0; i < 4; ++i) TEST_ASSERT_EQUAL_UINT32(0, s.channel(i).frames);
    // Полный кадр OpenRGB в канал 4 тоже собирается целиком.
    send_openrgb_frame(s, 4, LEDS, 76);
    assert_pattern(s.channel(4).frame, 0, LEDS, 76);
    TEST_ASSERT_EQUAL_UINT16(LEDS, s.channel(4).frame_len);
}

// Биты канала — только 0..3: 0x80|ch и 0x10|ch адресуют канал ch.
static void test_light_channel_bits() {
    for (uint8_t ch = 0; ch < AURA_TOTAL_CHANNELS; ++ch) {
        AuraLightState s;
        uint8_t pkt[AURA_REPORT_SIZE];
        make_direct_simple(pkt, ch, 0, 20, true, 80 + ch);  // pkt[1] = 0x80 | ch
        s.onDirect(pkt);
        for (uint8_t j = 0; j < AURA_TOTAL_CHANNELS; ++j) {
            if (j == ch) {
                assert_pattern(s.channel(j).frame, 0, 20, 80 + ch);
                TEST_ASSERT_EQUAL_UINT32(1, s.channel(j).frames);
            } else {
                assert_zero(s.channel(j).frame, 0, LEDS);
                TEST_ASSERT_EQUAL_UINT32(0, s.channel(j).frames);
            }
        }
    }
}

// Каналы независимы: сборка/apply одного не трогает другой (в т.ч. его pending_len).
static void test_light_channels_independent() {
    AuraLightState s;
    uint8_t pkt[AURA_REPORT_SIZE];
    // Канал 2: частичная сборка без apply.
    make_direct_simple(pkt, 2, 0, 20, false, 91);
    s.onDirect(pkt);
    // Канал 0: полный кадр.
    send_openrgb_frame(s, 0, LEDS, 92);
    const AuraChannelState& c0 = s.channel(0);
    const AuraChannelState& c2 = s.channel(2);
    assert_pattern(c0.frame, 0, LEDS, 92);
    TEST_ASSERT_EQUAL_UINT32(1, c0.frames);
    assert_pattern(c2.direct, 0, 20, 91);
    assert_zero(c2.frame, 0, LEDS);
    TEST_ASSERT_EQUAL_UINT16(20, c2.pending_len);
    TEST_ASSERT_EQUAL_UINT32(0, c2.frames);
    TEST_ASSERT_EQUAL_HEX8(AURA_DEFAULT_MODE, c2.mode);
    // Канал 2 применяется своим кадром, канал 0 не меняется.
    make_direct_simple(pkt, 2, 20, 20, true, 91);
    s.onDirect(pkt);
    assert_pattern(c2.frame, 0, 40, 91);
    TEST_ASSERT_EQUAL_UINT16(40, c2.frame_len);
    assert_pattern(c0.frame, 0, LEDS, 92);
    TEST_ASSERT_EQUAL_UINT32(1, c0.frames);
    // Каналы 1 и 3 не тронуты.
    TEST_ASSERT_EQUAL_UINT32(0, s.channel(1).frames);
    assert_zero(s.channel(1).direct, 0, LEDS);
    TEST_ASSERT_EQUAL_UINT32(0, s.channel(3).frames);
}

// Apply с меньшей длиной: хвост frame гасится, direct не очищается.
static void test_light_shorter_apply_blanks_tail() {
    AuraLightState s;
    send_openrgb_frame(s, 0, LEDS, 101);
    uint8_t pkt[AURA_REPORT_SIZE];
    make_direct_simple(pkt, 0, 0, 10, true, 102);
    s.onDirect(pkt);
    const AuraChannelState& c = s.channel(0);
    assert_pattern(c.frame, 0, 10, 102);
    assert_zero(c.frame, 10, LEDS);
    TEST_ASSERT_EQUAL_UINT16(10, c.frame_len);
    TEST_ASSERT_EQUAL_UINT16(0, c.pending_len);
    TEST_ASSERT_EQUAL_UINT32(2, c.frames);
    assert_pattern(c.direct, 0, 10, 102);
    assert_pattern(c.direct, 10, LEDS, 101);  // старые данные остались
}

// pending_len сбрасывается после apply: следующий короткий кадр не тянет длину прошлого.
static void test_light_pending_reset_after_apply() {
    AuraLightState s;
    send_openrgb_frame(s, 1, 60, 111);
    TEST_ASSERT_EQUAL_UINT16(60, s.channel(1).frame_len);
    send_openrgb_frame(s, 1, 20, 112);
    const AuraChannelState& c = s.channel(1);
    TEST_ASSERT_EQUAL_UINT16(20, c.frame_len);
    assert_pattern(c.frame, 0, 20, 112);
    assert_zero(c.frame, 20, LEDS);
}

// Apply с count == 0.
static void test_light_apply_count_zero() {
    // Новый канал: frame_len 0, кадр пустой, но применён.
    AuraLightState s;
    s.consumeDirty();
    uint8_t pkt[AURA_REPORT_SIZE];
    make_direct_simple(pkt, 0, 0, 0, true, 121);
    s.onDirect(pkt);
    const AuraChannelState& c = s.channel(0);
    TEST_ASSERT_EQUAL_UINT16(0, c.frame_len);
    TEST_ASSERT_EQUAL_UINT32(1, c.frames);
    TEST_ASSERT_EQUAL_HEX8(AURA_MODE_DIRECT, c.mode);
    assert_zero(c.frame, 0, LEDS);
    assert_zero(c.direct, 0, LEDS);
    TEST_ASSERT_TRUE(s.consumeDirty());

    // После частичной сборки (20 LED) apply с count 0 применяет накопленное.
    AuraLightState s2;
    make_direct_simple(pkt, 0, 0, 20, false, 122);
    s2.onDirect(pkt);
    make_direct_simple(pkt, 0, 5, 0, true, 123);
    s2.onDirect(pkt);
    const AuraChannelState& c2 = s2.channel(0);
    TEST_ASSERT_EQUAL_UINT16(20, c2.frame_len);
    assert_pattern(c2.frame, 0, 20, 122);
    assert_zero(c2.frame, 20, LEDS);

    // После полного кадра apply count 0 без новых данных: pending_len 0 → frame гасится целиком.
    AuraLightState s3;
    send_openrgb_frame(s3, 0, LEDS, 124);
    make_direct_simple(pkt, 0, 0, 0, true, 125);
    s3.onDirect(pkt);
    const AuraChannelState& c3 = s3.channel(0);
    TEST_ASSERT_EQUAL_UINT16(0, c3.frame_len);
    assert_zero(c3.frame, 0, LEDS);
    assert_pattern(c3.direct, 0, LEDS, 124);
    TEST_ASSERT_EQUAL_UINT32(2, c3.frames);
}

// consumeDirty: true только после изменений, сбрасывается.
static void test_light_consume_dirty() {
    AuraLightState s;
    TEST_ASSERT_TRUE(s.consumeDirty());
    TEST_ASSERT_FALSE(s.consumeDirty());
    uint8_t pkt[AURA_REPORT_SIZE];
    make_direct_simple(pkt, 0, 0, 20, false, 131);
    s.onDirect(pkt);
    TEST_ASSERT_FALSE(s.consumeDirty());
    make_direct_simple(pkt, 0, 20, 20, true, 131);
    s.onDirect(pkt);
    TEST_ASSERT_TRUE(s.consumeDirty());
    TEST_ASSERT_FALSE(s.consumeDirty());
    make_effect(pkt, 1, AURA_MODE_STATIC, 1, 2, 3);
    s.onEffect(pkt);
    TEST_ASSERT_TRUE(s.consumeDirty());
    TEST_ASSERT_FALSE(s.consumeDirty());
    // Несколько изменений подряд — одно true.
    s.onEffect(pkt);
    s.onEffect(pkt);
    TEST_ASSERT_TRUE(s.consumeDirty());
    TEST_ASSERT_FALSE(s.consumeDirty());
}

// onEffect: режим и цвет меняются, буферы и счётчики — нет.
static void test_light_effect_sets_mode_color() {
    AuraLightState s;
    uint8_t pkt[AURA_REPORT_SIZE];
    make_direct_simple(pkt, 3, 0, 20, false, 141);  // накопить pending в канале 3
    s.onDirect(pkt);
    s.consumeDirty();
    Snapshot before;
    take(s, before);
    make_effect(pkt, 3, AURA_MODE_BREATHING, 10, 20, 30);
    pkt[7] = 0xEE;  // мусор дальше — не влияет
    s.onEffect(pkt);
    const AuraChannelState& c = s.channel(3);
    TEST_ASSERT_EQUAL_HEX8(AURA_MODE_BREATHING, c.mode);
    TEST_ASSERT_EQUAL_HEX8(10, c.r);
    TEST_ASSERT_EQUAL_HEX8(20, c.g);
    TEST_ASSERT_EQUAL_HEX8(30, c.b);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(before.ch[3].direct, c.direct, LEDS * 3);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(before.ch[3].frame, c.frame, LEDS * 3);
    TEST_ASSERT_EQUAL_UINT16(20, c.pending_len);
    TEST_ASSERT_EQUAL_UINT16(0, c.frame_len);
    TEST_ASSERT_EQUAL_UINT32(0, c.frames);
    TEST_ASSERT_TRUE(s.consumeDirty());
    // Остальные каналы не тронуты.
    for (uint8_t i = 0; i < 3; ++i) assert_channel_equal(before.ch[i], s.channel(i));
}

// onEffect с теми же значениями всё равно ставит dirty; любой номер режима сохраняется как есть.
static void test_light_effect_same_values_dirty() {
    AuraLightState s;
    s.consumeDirty();
    uint8_t pkt[AURA_REPORT_SIZE];
    make_effect(pkt, 0, AURA_DEFAULT_MODE, AURA_DEFAULT_COLOR_R, AURA_DEFAULT_COLOR_G, AURA_DEFAULT_COLOR_B);
    s.onEffect(pkt);
    TEST_ASSERT_TRUE(s.consumeDirty());
    const uint8_t modes[] = {AURA_MODE_OFF, AURA_MODE_FLASHING, AURA_MODE_SPECTRUM_CYCLE, AURA_MODE_RAINBOW, 0x10};
    for (uint8_t m : modes) {
        make_effect(pkt, 0, m, 1, 2, 3);
        s.onEffect(pkt);
        TEST_ASSERT_EQUAL_HEX8(m, s.channel(0).mode);
        TEST_ASSERT_TRUE(s.consumeDirty());
    }
}

// Переход в Direct через 0x3B показывает прежний frame (буферы не трогаются).
static void test_light_effect_back_to_direct() {
    AuraLightState s;
    send_openrgb_frame(s, 0, LEDS, 151);
    uint8_t pkt[AURA_REPORT_SIZE];
    make_effect(pkt, 0, AURA_MODE_STATIC, 255, 0, 0);
    s.onEffect(pkt);
    TEST_ASSERT_EQUAL_HEX8(AURA_MODE_STATIC, s.channel(0).mode);
    assert_pattern(s.channel(0).frame, 0, LEDS, 151);
    s.consumeDirty();
    make_effect(pkt, 0, AURA_MODE_DIRECT, 0, 0, 0);
    s.onEffect(pkt);
    const AuraChannelState& c = s.channel(0);
    TEST_ASSERT_EQUAL_HEX8(AURA_MODE_DIRECT, c.mode);
    assert_pattern(c.frame, 0, LEDS, 151);
    TEST_ASSERT_EQUAL_UINT16(LEDS, c.frame_len);
    TEST_ASSERT_EQUAL_UINT32(1, c.frames);
    TEST_ASSERT_TRUE(s.consumeDirty());
}

// onEffect: канал вне диапазона (весь байт pkt[1], без маски) — игнор, dirty нет.
static void test_light_effect_channel_out_of_range() {
    AuraLightState s;
    s.consumeDirty();
    Snapshot before;
    take(s, before);
    uint8_t pkt[AURA_REPORT_SIZE];
    const uint8_t chans[] = {AURA_TOTAL_CHANNELS, 0x0F, 0x10, 0x80, 0x81, 0xFF};
    for (uint8_t ch : chans) {
        make_effect(pkt, ch, AURA_MODE_RAINBOW, 9, 9, 9);
        s.onEffect(pkt);
        assert_same(s, before);
        TEST_ASSERT_FALSE(s.consumeDirty());
    }
}

// onEffect: канал логотипа (4) валиден.
static void test_light_effect_logo_channel() {
    AuraLightState s;
    s.consumeDirty();
    uint8_t pkt[AURA_REPORT_SIZE];
    make_effect(pkt, AURA_LOGO_CHANNEL, AURA_MODE_BREATHING, 7, 8, 9);
    s.onEffect(pkt);
    const AuraChannelState& c = s.channel(AURA_LOGO_CHANNEL);
    TEST_ASSERT_EQUAL_HEX8(AURA_MODE_BREATHING, c.mode);
    TEST_ASSERT_EQUAL_HEX8(7, c.r);
    TEST_ASSERT_EQUAL_HEX8(8, c.g);
    TEST_ASSERT_EQUAL_HEX8(9, c.b);
    TEST_ASSERT_TRUE(s.consumeDirty());
}

// ---------- onSpeed (0x3C, правка 3.1) ----------

// onSpeed пишет speed_effect = pkt[3], speed = pkt[4], ставит dirty; другие поля не трогает.
static void test_light_speed_sets_fields() {
    for (uint8_t ch = 0; ch < AURA_TOTAL_CHANNELS; ++ch) {
        AuraLightState s;
        send_openrgb_frame(s, ch, 40, 401 + ch);
        uint8_t pkt[AURA_REPORT_SIZE];
        make_direct_simple(pkt, ch, 60, 20, false, 402 + ch);  // pending без apply
        s.onDirect(pkt);
        make_effect(pkt, ch, AURA_MODE_RAINBOW, 1, 2, 3);
        s.onEffect(pkt);
        s.consumeDirty();
        Snapshot before;
        take(s, before);

        make_speed(pkt, ch, 0x05, 0xC8);
        pkt[2] = 0x77;  // мусор вне полей
        pkt[5] = 0x66;
        s.onSpeed(pkt);
        TEST_ASSERT_TRUE(s.consumeDirty());
        TEST_ASSERT_FALSE(s.consumeDirty());

        const AuraChannelState& c = s.channel(ch);
        TEST_ASSERT_EQUAL_HEX8(0x05, c.speed_effect);
        TEST_ASSERT_EQUAL_HEX8(0xC8, c.speed);
        // Остальные поля канала — как до onSpeed.
        AuraChannelState exp = before.ch[ch];
        exp.speed_effect = 0x05;
        exp.speed = 0xC8;
        assert_channel_equal(exp, c);
        // Другие каналы не тронуты.
        for (uint8_t j = 0; j < AURA_TOTAL_CHANNELS; ++j)
            if (j != ch) assert_channel_equal(before.ch[j], s.channel(j));
    }
}

// onSpeed с теми же значениями всё равно ставит dirty; значения перезаписываются.
static void test_light_speed_same_values_dirty() {
    AuraLightState s;
    s.consumeDirty();
    uint8_t pkt[AURA_REPORT_SIZE];
    make_speed(pkt, 0, 0, 0);
    s.onSpeed(pkt);
    TEST_ASSERT_TRUE(s.consumeDirty());
    make_speed(pkt, 0, 3, 10);
    s.onSpeed(pkt);
    make_speed(pkt, 0, 4, 20);
    s.onSpeed(pkt);
    TEST_ASSERT_EQUAL_HEX8(4, s.channel(0).speed_effect);
    TEST_ASSERT_EQUAL_HEX8(20, s.channel(0).speed);
    TEST_ASSERT_TRUE(s.consumeDirty());
}

// onSpeed: канал вне диапазона (весь байт pkt[1]) — игнор, dirty нет.
static void test_light_speed_channel_out_of_range() {
    AuraLightState s;
    s.consumeDirty();
    Snapshot before;
    take(s, before);
    uint8_t pkt[AURA_REPORT_SIZE];
    const uint8_t chans[] = {AURA_TOTAL_CHANNELS, 0x0F, 0x10, 0x80, 0x84, 0xFF};
    for (uint8_t ch : chans) {
        make_speed(pkt, ch, 1, 2);
        s.onSpeed(pkt);
        assert_same(s, before);
        TEST_ASSERT_FALSE(s.consumeDirty());
    }
}

// Direct и эффект не трогают speed-поля.
static void test_light_speed_untouched_by_others() {
    AuraLightState s;
    uint8_t pkt[AURA_REPORT_SIZE];
    make_speed(pkt, 1, 9, 99);
    s.onSpeed(pkt);
    send_openrgb_frame(s, 1, LEDS, 411);
    make_effect(pkt, 1, AURA_MODE_STATIC, 1, 1, 1);
    s.onEffect(pkt);
    TEST_ASSERT_EQUAL_HEX8(9, s.channel(1).speed_effect);
    TEST_ASSERT_EQUAL_HEX8(99, s.channel(1).speed);
}

// ---------- config.h, раздел 16 ----------

static void test_cfg31_defaults() {
    TEST_ASSERT_EQUAL(5, AURA_TOTAL_CHANNELS);
    TEST_ASSERT_EQUAL(4, AURA_LOGO_CHANNEL);
    TEST_ASSERT_EQUAL_HEX8(0x1F, AURA_CHANNEL_MASK);
    TEST_ASSERT_EQUAL(90, AURA_TABLE_LEDS_PER_CHANNEL);
    TEST_ASSERT_EQUAL(4, AURA_STATUS_LED_CHANNEL);
    TEST_ASSERT_EQUAL(128, AURA_STATUS_LED_BRIGHTNESS);
    TEST_ASSERT_EQUAL(4, AURA_REPORTED_CHANNELS);  // остаётся 4
    // Ограничения из static_assert контракта.
    TEST_ASSERT_TRUE(AURA_REPORTED_CHANNELS <= AURA_TOTAL_CHANNELS);
    TEST_ASSERT_TRUE(AURA_TOTAL_CHANNELS <= 8);
    TEST_ASSERT_TRUE(AURA_LOGO_CHANNEL < AURA_TOTAL_CHANNELS);
    TEST_ASSERT_TRUE(AURA_STATUS_LED_CHANNEL < AURA_TOTAL_CHANNELS);
    // HAL Armoury Crate считает каналы как popcount(маски): должно быть 5.
    TEST_ASSERT_EQUAL(5, popcount8(static_cast<uint8_t>(AURA_CHANNEL_MASK)));
}

void run_light_tests() {
    RUN_TEST(test_cfg31_defaults);
    RUN_TEST(test_light_logo_channel_direct);
    RUN_TEST(test_light_effect_logo_channel);
    RUN_TEST(test_light_speed_sets_fields);
    RUN_TEST(test_light_speed_same_values_dirty);
    RUN_TEST(test_light_speed_channel_out_of_range);
    RUN_TEST(test_light_speed_untouched_by_others);
    RUN_TEST(test_cfg3_defaults);
    RUN_TEST(test_cfg3_readback_default_off);
    RUN_TEST(test_light_mode_enum);
    RUN_TEST(test_light_initial_state);
    RUN_TEST(test_light_openrgb_frame);
    RUN_TEST(test_light_multiple_frames);
    RUN_TEST(test_light_no_apply_keeps_frame);
    RUN_TEST(test_light_out_of_order_offsets);
    RUN_TEST(test_light_overlapping_packets);
    RUN_TEST(test_light_count_clamped);
    RUN_TEST(test_light_beyond_leds_dropped);
    RUN_TEST(test_light_offset_overflow_flag);
    RUN_TEST(test_light_channel_out_of_range_direct);
    RUN_TEST(test_light_channel_bits);
    RUN_TEST(test_light_channels_independent);
    RUN_TEST(test_light_shorter_apply_blanks_tail);
    RUN_TEST(test_light_pending_reset_after_apply);
    RUN_TEST(test_light_apply_count_zero);
    RUN_TEST(test_light_consume_dirty);
    RUN_TEST(test_light_effect_sets_mode_color);
    RUN_TEST(test_light_effect_same_values_dirty);
    RUN_TEST(test_light_effect_back_to_direct);
    RUN_TEST(test_light_effect_channel_out_of_range);
}
