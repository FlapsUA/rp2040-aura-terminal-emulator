// Эмулятор ASUS ROG Aura Terminal на RP2040: USB HID + Direct + вывод на ленты (этап 3).
// Контракт: docs/architecture.md, разделы 7 и 13; вывод — docs/adr/0001-led-output-pio-dma.md.
//
// Поток данных:
//   USB OUT (IRQ-контекст TinyUSB) -> aura_normalize_out_report -> g_rx_queue.push
//   loop(): g_rx_queue.pop -> [hex-лог] -> AuraProtocol::handle -> sendReport(0xEC, reply, 63)
//   loop(): если состояние подсветки изменилось и драйверы свободны -> render -> яркость ->
//           лимит тока -> GRB -> Ws2812Pio::show (DMA, без блокировки)
// Устройство не шлёт IN-репорты по своей инициативе — только ответы на запросы.

#include <Arduino.h>
#include <Adafruit_TinyUSB.h>

#include "aura_hid_descriptor.h"
#include "aura_light.h"
#include "aura_protocol.h"
#include "aura_render.h"
#include "aura_usb.h"
#include "config.h"
#include "debug_log.h"
#include "ws2812_pio.h"

static_assert(CFG_TUD_HID_EP_BUFSIZE >= AURA_REPORT_SIZE + 1,
              "буфер HID в TinyUSB должен вмещать Report ID + 64 байта OUT (см. include/aura_tusb_config.h)");
static_assert(AURA_INPUT_REPORT_SIZE + 1 <= 64,
              "IN-репорт с Report ID должен помещаться в один пакет 64 байта (правка 2.1)");
static_assert(AURA_INPUT_REPORT_SIZE <= AURA_REPORT_SIZE, "IN-репорт отправляется из 64-байтного буфера reply");

namespace {

// Максимальный размер пакета interrupt-endpoint на Full Speed
constexpr uint16_t kHidEpMaxPacket = 64;
// Интервал опроса HID-endpoint'ов, мс
constexpr uint8_t kHidPollIntervalMs = 1;
// Сколько ждать готовности IN-endpoint'а перед отправкой ответа, мс
constexpr uint32_t kReplyTimeoutMs = 100;
// Длина endpoint-дескриптора
constexpr uint8_t kEpDescLen = 7;

// HID-интерфейс с исправленным дескриптором интерфейса (HID report descriptor — в
// lib/aura_core/aura_hid_descriptor.cpp). После генерации базовым классом делаем две правки:
//
// 1) wMaxPacketSize = 64 у всех endpoint'ов. Базовый класс берёт его из CFG_TUD_HID_EP_BUFSIZE,
//    а мы подняли буфер до 65 (include/aura_tusb_config.h); 65 недопустимо для interrupt-endpoint'а
//    на Full Speed. OUT-репорт (ID + 64 = 65 байт) приходит транзакциями 64 + 1.
//
// 2) Порядок endpoint'ов: сначала IN, потом OUT. Штатный макрос TUD_HID_INOUT_DESCRIPTOR кладёт
//    OUT первым. Порядок важен: hidd_open -> usbd_open_edpt_pair открывает endpoint'ы в порядке
//    дескриптора, а dcd_rp2040.c (hw_endpoint_alloc) выделяет каждому interrupt-endpoint'у
//    ровно 64 байта DPRAM подряд. Второй пакет 65-байтной передачи ложится в dpram_buf + 64,
//    т.е. в буфер СЛЕДУЮЩЕГО выделенного endpoint'а. IN шлёт ровно один пакет (ID + 63, правка 2.1),
//    а OUT принимает 64 + 1 — поэтому HID OUT должен быть последним выделенным endpoint'ом,
//    тогда его второй пакет попадает в свободную DPRAM. При OUT первым второй байт OUT-передачи
//    затирал бы буфер HID IN. CDC (если включён) выделяется раньше HID и не мешает.
class AuraHid : public Adafruit_USBD_HID {
public:
    using Adafruit_USBD_HID::Adafruit_USBD_HID;

    uint16_t getInterfaceDescriptor(uint8_t itfnum_deprecated, uint8_t* buf, uint16_t bufsize) override {
        const uint16_t len = Adafruit_USBD_HID::getInterfaceDescriptor(itfnum_deprecated, buf, bufsize);
        if (buf == nullptr || len == 0) {
            return len;  // запрос только длины дескриптора
        }

        // Обходим дескрипторы: [0] = bLength, [1] = bDescriptorType; у endpoint'а [2] = адрес,
        // [4..5] = wMaxPacketSize. Запоминаем смещения первых двух endpoint'ов.
        uint16_t ep_pos[2] = {0, 0};
        uint8_t ep_count = 0;
        for (uint16_t i = 0; i + 1u < len && buf[i] != 0; i = static_cast<uint16_t>(i + buf[i])) {
            if (buf[i + 1] == TUSB_DESC_ENDPOINT && buf[i] == kEpDescLen && i + kEpDescLen <= len) {
                buf[i + 4] = static_cast<uint8_t>(kHidEpMaxPacket & 0xFF);
                buf[i + 5] = static_cast<uint8_t>(kHidEpMaxPacket >> 8);
                if (ep_count < 2) {
                    ep_pos[ep_count] = i;
                }
                ++ep_count;
            }
        }

        // Два endpoint'а подряд и первый из них OUT -> меняем местами, чтобы IN шёл первым
        if (ep_count == 2 && ep_pos[1] == ep_pos[0] + kEpDescLen &&
            tu_edpt_dir(buf[ep_pos[0] + 2]) == TUSB_DIR_OUT && tu_edpt_dir(buf[ep_pos[1] + 2]) == TUSB_DIR_IN) {
            uint8_t tmp[kEpDescLen];
            memcpy(tmp, buf + ep_pos[0], kEpDescLen);
            memcpy(buf + ep_pos[0], buf + ep_pos[1], kEpDescLen);
            memcpy(buf + ep_pos[1], tmp, kEpDescLen);
        }
        return len;
    }
};

AuraHid g_hid(AURA_HID_REPORT_DESCRIPTOR, static_cast<uint16_t>(AURA_HID_REPORT_DESCRIPTOR_SIZE),
              HID_ITF_PROTOCOL_NONE, kHidPollIntervalMs, /*has_out_endpoint=*/true);

// Очередь: писатель — USB-колбэк, читатель — loop()
AuraRxQueue g_rx_queue;

// Состояние подсветки (режимы, Direct-кадры); меняется только из loop() через протокол
AuraLightState g_light;

AuraProtocol g_protocol(AURA_FW_VERSION, AURA_REPORTED_CHANNELS, &g_light);

// ---------------- Вывод на ленты (этап 3, ADR 0001) ----------------
static_assert(AURA_PHYSICAL_CHANNELS <= AURA_REPORTED_CHANNELS,
              "физических каналов не может быть больше, чем сообщается хосту");

constexpr uint8_t kChannelPins[] = AURA_CHANNEL_PINS;
static_assert(sizeof(kChannelPins) >= AURA_PHYSICAL_CHANNELS, "в AURA_CHANNEL_PINS меньше пинов, чем каналов");

// Длина и ток LED каждого физического канала (правки 3.3/3.4): канал c рендерится, учитывается
// в лимите тока и выводится ровно kStripLedsInit[c] LED. AuraLightState по-прежнему принимает
// все AURA_LEDS_PER_CHANNEL; лишнее просто не выводится.
constexpr uint16_t kStripLedsInit[] = AURA_STRIP_LEDS_LIST;
constexpr uint32_t kMaPerColorInit[] = AURA_LED_MA_PER_COLOR_LIST;
static_assert(sizeof(kStripLedsInit) / sizeof(kStripLedsInit[0]) >= AURA_PHYSICAL_CHANNELS,
              "в AURA_STRIP_LEDS_LIST меньше значений, чем физических каналов");
static_assert(sizeof(kMaPerColorInit) / sizeof(kMaPerColorInit[0]) >= AURA_PHYSICAL_CHANNELS,
              "в AURA_LED_MA_PER_COLOR_LIST меньше значений, чем физических каналов");

// Все длины физических каналов в диапазоне 1..AURA_LEDS_PER_CHANNEL
constexpr bool strip_leds_valid() {
    for (size_t c = 0; c < AURA_PHYSICAL_CHANNELS; ++c) {
        if (kStripLedsInit[c] < 1 || kStripLedsInit[c] > AURA_LEDS_PER_CHANNEL) {
            return false;
        }
    }
    return true;
}
static_assert(strip_leds_valid(), "каждое значение AURA_STRIP_LEDS_LIST должно быть 1..AURA_LEDS_PER_CHANNEL");

// Самый длинный физический канал — размер общих буферов
constexpr size_t max_strip_leds() {
    size_t m = 0;
    for (size_t c = 0; c < AURA_PHYSICAL_CHANNELS; ++c) {
        if (kStripLedsInit[c] > m) {
            m = kStripLedsInit[c];
        }
    }
    return m;
}
constexpr size_t kMaxStripLeds = max_strip_leds();

// Ленты: PIO0, state machine 0..3 (по одной на канал)
Ws2812Pio g_strips[AURA_PHYSICAL_CHANNELS];

#if AURA_STATUS_LED_PIN >= 0
// Статусный диод: PIO1, state machine 0
Ws2812Pio g_status_led;
#endif

// RGB-буферы физических каналов: у каждого канала своя строка длиной самого длинного канала
// (kMaxStripLeds), используются первые kStripLedsInit[c] LED
uint8_t g_rgb[AURA_PHYSICAL_CHANNELS][kMaxStripLeds * 3];
// Слова GRB для одного канала; драйвер копирует их к себе в show(), поэтому буфер общий
uint32_t g_words[kMaxStripLeds];

// Аргументы aura_current_scale_multi: указатели на строки g_rgb, длины и токи каналов
const uint8_t* const kRgbRows[AURA_PHYSICAL_CHANNELS] = {
#if AURA_PHYSICAL_CHANNELS >= 1
    g_rgb[0],
#endif
#if AURA_PHYSICAL_CHANNELS >= 2
    g_rgb[1],
#endif
#if AURA_PHYSICAL_CHANNELS >= 3
    g_rgb[2],
#endif
#if AURA_PHYSICAL_CHANNELS >= 4
    g_rgb[3],
#endif
};
// Заполняются в setup() из первых AURA_PHYSICAL_CHANNELS значений списков
size_t g_strip_leds[AURA_PHYSICAL_CHANNELS];
uint32_t g_ma_per_color[AURA_PHYSICAL_CHANNELS];

// Есть изменение состояния, ещё не выведенное на ленты (драйвер был занят)
bool g_frame_pending = false;

bool drivers_busy() {
    for (const auto& strip : g_strips) {
        if (strip.busy()) {
            return true;
        }
    }
#if AURA_STATUS_LED_PIN >= 0
    if (g_status_led.busy()) {
        return true;
    }
#endif
    return false;
}

// Отрисовка всех физических каналов, яркость, лимит тока, перевод в GRB и запуск вывода.
// Вызывается только когда все драйверы свободны.
void render_and_show() {
    const uint32_t t0 = micros();

    for (uint8_t c = 0; c < AURA_PHYSICAL_CHANNELS; ++c) {
        aura_render_channel(g_light.channel(c), g_rgb[c], g_strip_leds[c]);
        aura_scale_rgb(g_rgb[c], g_strip_leds[c], static_cast<uint8_t>(AURA_BRIGHTNESS));
    }
    // Лимит тока — по всем физическим каналам сразу, у каждого своя длина и свой ток LED
    const uint8_t scale = aura_current_scale_multi(kRgbRows, g_strip_leds, g_ma_per_color,
                                                   AURA_PHYSICAL_CHANNELS, AURA_MAX_CURRENT_MA);

    for (uint8_t c = 0; c < AURA_PHYSICAL_CHANNELS; ++c) {
        const size_t n = g_strip_leds[c];
        uint8_t* src = g_rgb[c];
        aura_scale_rgb(src, n, scale);
        for (size_t i = 0; i < n; ++i) {
            g_words[i] = Ws2812Pio::pack(src[i * 3 + 0], src[i * 3 + 1], src[i * 3 + 2]);
        }
        g_strips[c].show(g_words, n);
    }

#if AURA_STATUS_LED_PIN >= 0
    // Статусный диод (правка 3.1) показывает LED 0 канала AURA_STATUS_LED_CHANNEL (по умолчанию —
    // канал логотипа Armoury Crate), отрендеренного так же, как ленты: render -> AURA_BRIGHTNESS ->
    // x AURA_STATUS_LED_BRIGHTNESS / 255. В лимит тока не входит. Рендерим отдельно (1 LED),
    // т.к. канал логотипа (и любые каналы >= AURA_PHYSICAL_CHANNELS) на ленты не выводятся.
    uint8_t status_rgb[3];
    aura_render_channel(g_light.channel(AURA_STATUS_LED_CHANNEL), status_rgb, 1);
    aura_scale_rgb(status_rgb, 1, static_cast<uint8_t>(AURA_BRIGHTNESS));
    aura_scale_rgb(status_rgb, 1, static_cast<uint8_t>(AURA_STATUS_LED_BRIGHTNESS));
    const uint32_t status_word = Ws2812Pio::pack(status_rgb[0], status_rgb[1], status_rgb[2]);
    g_status_led.show(&status_word, 1);
#endif

    aura_log_render(micros() - t0, scale);
}

// Колбэк SET_REPORT / данных OUT-endpoint'а. Вызывается из tud_task(), который на RP2040
// крутится в программном IRQ, поэтому здесь только нормализация и push — никаких логов,
// ответов и ожиданий.
// TinyUSB передаёт сюда два вида данных:
//  - OUT-endpoint: report_id = 0, report_type = INVALID(0), Report ID стоит первым байтом buffer;
//  - control SET_REPORT: report_id = 0xEC, ID из буфера уже отрезан.
// Оба варианта приводит к 64 байтам aura_normalize_out_report.
void on_set_report(uint8_t report_id, hid_report_type_t report_type, uint8_t const* buffer,
                   uint16_t bufsize) {
    if (report_type == HID_REPORT_TYPE_INPUT || report_type == HID_REPORT_TYPE_FEATURE) {
        return;  // в дескрипторе нет Feature-репортов, Input хост не присылает
    }
    uint8_t pkt[AURA_REPORT_SIZE];
    if (aura_normalize_out_report(report_id, buffer, bufsize, pkt)) {
        g_rx_queue.push(pkt);  // при переполнении пакет отбрасывается, счётчик dropped() растёт
    }
}

// Отправить ответ (первые AURA_INPUT_REPORT_SIZE = 63 байта reply) с Report ID 0xEC. Ждёт готовности IN-endpoint'а
// не дольше kReplyTimeoutMs; tud_task() при этом продолжает работать в IRQ.
bool send_reply(const uint8_t reply[AURA_REPORT_SIZE]) {
    const uint32_t start = millis();
    while (!g_hid.ready()) {
        if (!TinyUSBDevice.mounted() || (millis() - start) > kReplyTimeoutMs) {
            return false;
        }
        yield();
    }
    // Только 63 байта: ID + 63 = один пакет 64 байта (правка 2.1); reply[63] по контракту всегда 0
    return g_hid.sendReport(AURA_REPORT_ID, reply, AURA_INPUT_REPORT_SIZE);
}

uint32_t g_last_dropped = 0;

}  // namespace

void setup() {
    aura_log_begin();

    // Драйверы лент: PIO0, SM0..SM(N-1); пины — первые AURA_PHYSICAL_CHANNELS из AURA_CHANNEL_PINS
    for (uint8_t c = 0; c < AURA_PHYSICAL_CHANNELS; ++c) {
        g_strip_leds[c] = kStripLedsInit[c];
        g_ma_per_color[c] = kMaPerColorInit[c];
        if (!g_strips[c].init(kChannelPins[c], pio0, c)) {
            aura_log_text("LED strip init failed");
        }
    }
#if AURA_STATUS_LED_PIN >= 0
    if (!g_status_led.init(AURA_STATUS_LED_PIN, pio1, 0)) {
        aura_log_text("status LED init failed");
    }
#endif

    // К моменту setup() ядро уже вызвало TinyUSBDevice.begin() (TinyUSB_Device_Init в main.cpp ядра),
    // и тот добавил в конфигурацию CDC (Serial) и мог начать энумерацию.
    // Сначала отключаемся от шины, чтобы хост не читал дескрипторы во время их пересборки.
    TinyUSBDevice.detach();

#if !AURA_DEBUG_USE_CDC
    // Отключение CDC. Adafruit_USBD_CDC::end() вызывает TinyUSBDevice.clearConfiguration():
    // конфигурационный дескриптор сбрасывается до пустого (без CDC), device-дескриптор —
    // к bDeviceClass = 0 (вместо MISC/IAD), таблица строк — к умолчаниям, а счётчик
    // экземпляров CDC обнуляется. Это штатный публичный путь библиотеки; альтернатива
    // -DCFG_TUD_CDC=0 ломает ядро, которое ссылается на Serial.
    // Следствие: нет 1200-baud reset — прошивать через BOOTSEL (диск RPI-RP2) или picotool.
    // Строки/ID задаются ПОСЛЕ этого вызова, иначе clearConfiguration их затрёт.
    Serial.end();
#endif

    TinyUSBDevice.setID(AURA_USB_VID, AURA_USB_PID);
    TinyUSBDevice.setManufacturerDescriptor(AURA_USB_MANUFACTURER);
    TinyUSBDevice.setProductDescriptor(AURA_USB_PRODUCT);
    TinyUSBDevice.setSerialDescriptor(AURA_USB_SERIAL);

    g_hid.setReportCallback(nullptr, on_set_report);  // GET_REPORT не поддерживаем -> STALL
    g_hid.begin();

    // Переподключение: хост заново энумерирует устройство с новыми дескрипторами
    delay(10);
    TinyUSBDevice.attach();

    aura_log_text("Aura Terminal emulator: HID ready");
}

void loop() {
    uint8_t pkt[AURA_REPORT_SIZE];
    uint8_t reply[AURA_REPORT_SIZE];

    while (g_rx_queue.pop(pkt)) {
        aura_log_packet("RX", pkt, AURA_REPORT_SIZE);
        if (g_protocol.handle(pkt, reply)) {
            if (send_reply(reply)) {
                aura_log_packet("TX", reply, AURA_INPUT_REPORT_SIZE);
            } else {
                aura_log_text("TX failed: HID not ready");
            }
        }
    }

    // Вывод: изменение запоминается, а кадр строится из текущего состояния, только когда все
    // драйверы свободны. Если заняты — кадр откладывается до следующего прохода (не теряется;
    // несколько изменений за время вывода сливаются в один кадр с последним состоянием).
    // Последний кадр держится, пока не придёт новый: таймаутов нет.
    if (g_light.consumeDirty()) {
        g_frame_pending = true;
    }
    if (g_frame_pending && !drivers_busy()) {
        g_frame_pending = false;
        render_and_show();
    }

    const uint32_t dropped = g_rx_queue.dropped();
    if (dropped != g_last_dropped) {
        g_last_dropped = dropped;
        aura_log_dropped(dropped);
    }
}
