// Значения по умолчанию из таблицы раздела 2 контракта (config.h).
#include <unity.h>
#include <cstring>

#include "config.h"
#include "test_groups.h"

// USB-идентификаторы устройства.
static void test_config_usb_ids() {
    TEST_ASSERT_EQUAL_HEX16(0x0B05, AURA_USB_VID);
    TEST_ASSERT_EQUAL_HEX16(0x1889, AURA_USB_PID);
}

// Строки USB-дескриптора (помечены TODO в контракте, но значения по умолчанию заданы).
static void test_config_usb_strings() {
    TEST_ASSERT_EQUAL_STRING("ASUSTeK Computer Inc.", AURA_USB_MANUFACTURER);
    TEST_ASSERT_EQUAL_STRING("AURA LED Controller", AURA_USB_PRODUCT);
    TEST_ASSERT_EQUAL_STRING("9876543210", AURA_USB_SERIAL);
}

// Usage Page / Usage HID-интерфейса.
static void test_config_hid_usage() {
    TEST_ASSERT_EQUAL_HEX16(0xFF72, AURA_HID_USAGE_PAGE);
    TEST_ASSERT_EQUAL_HEX16(0x00A1, AURA_HID_USAGE);
}

// Report ID и размер данных репорта.
static void test_config_report() {
    TEST_ASSERT_EQUAL_HEX8(0xEC, AURA_REPORT_ID);
    TEST_ASSERT_EQUAL(64, AURA_REPORT_SIZE);
}

// Версия прошивки: точная строка по умолчанию и ограничение длины ≤ 15.
static void test_config_fw_version() {
    TEST_ASSERT_EQUAL_STRING("AUTA0-S072-0101", AURA_FW_VERSION);
    TEST_ASSERT_TRUE(std::strlen(AURA_FW_VERSION) <= 15);
}

// Каналы, светодиоды, ток.
static void test_config_channels_and_limits() {
    TEST_ASSERT_EQUAL(4, AURA_REPORTED_CHANNELS);
    TEST_ASSERT_EQUAL(1, AURA_PHYSICAL_CHANNELS);
    TEST_ASSERT_TRUE(AURA_PHYSICAL_CHANNELS >= 1 && AURA_PHYSICAL_CHANNELS <= 4);
    TEST_ASSERT_EQUAL(120, AURA_LEDS_PER_CHANNEL);
    TEST_ASSERT_EQUAL(3000, AURA_MAX_CURRENT_MA);
}

// Глубина очереди: 32 и степень двойки.
static void test_config_rx_queue_depth() {
    TEST_ASSERT_EQUAL(32, AURA_RX_QUEUE_DEPTH);
    TEST_ASSERT_TRUE(AURA_RX_QUEUE_DEPTH > 0);
    TEST_ASSERT_EQUAL(0, AURA_RX_QUEUE_DEPTH & (AURA_RX_QUEUE_DEPTH - 1));
}

// Отладка по умолчанию выключена, лог в UART.
static void test_config_debug_defaults() {
    TEST_ASSERT_EQUAL(0, AURA_DEBUG);
    TEST_ASSERT_EQUAL(0, AURA_DEBUG_USE_CDC);
}

void run_config_tests() {
    RUN_TEST(test_config_usb_ids);
    RUN_TEST(test_config_usb_strings);
    RUN_TEST(test_config_hid_usage);
    RUN_TEST(test_config_report);
    RUN_TEST(test_config_fw_version);
    RUN_TEST(test_config_channels_and_limits);
    RUN_TEST(test_config_rx_queue_depth);
    RUN_TEST(test_config_debug_defaults);
}
