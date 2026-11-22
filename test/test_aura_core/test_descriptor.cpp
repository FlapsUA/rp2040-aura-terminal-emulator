// Правка 2.1 контракта: IN-репорт 63 байта, HID report descriptor (aura_hid_descriptor.h).
#include <unity.h>
#include <cstdint>
#include <cstddef>
#include <cstring>

#include "config.h"
#include "aura_hid_descriptor.h"
#include "aura_protocol.h"
#include "test_groups.h"

namespace {

// Результат разбора дескриптора по short items (не зависит от порядка элементов).
struct ParsedDescriptor {
    bool ok = true;                 // разбор дошёл ровно до конца, без long items и обрывов
    uint32_t usage_page = 0;        // первый Usage Page
    bool has_usage_page = false;
    uint32_t top_usage = 0;         // Usage, действующий на момент открытия коллекции
    bool has_top_usage = false;
    uint32_t collection_type = 0xFFFF;
    int collections_open = 0;       // сколько раз открыта Collection
    int collections_close = 0;      // сколько раз End Collection
    int max_depth = 0;
    bool depth_negative = false;    // End Collection без открытой коллекции
    uint32_t report_id = 0;
    int report_id_count = 0;
    int input_count = 0, output_count = 0, feature_count = 0;
    uint32_t input_report_size = 0, input_report_count = 0;
    uint32_t output_report_size = 0, output_report_count = 0;
    bool main_items_inside_collection = true;  // Input/Output внутри коллекции
};

// Разбор short items HID: prefix = tag(4) | type(2) | size(2), size 3 означает 4 байта.
ParsedDescriptor parse(const uint8_t* d, size_t n) {
    ParsedDescriptor p;
    uint32_t report_size = 0, report_count = 0;
    uint32_t last_usage = 0;
    bool have_usage = false;
    int depth = 0;
    size_t i = 0;
    while (i < n) {
        uint8_t prefix = d[i];
        if (prefix == 0xFE) {  // long item — не ожидается
            p.ok = false;
            return p;
        }
        size_t sz = prefix & 0x03;
        if (sz == 3) sz = 4;
        if (i + 1 + sz > n) {  // элемент обрывается
            p.ok = false;
            return p;
        }
        uint32_t val = 0;
        for (size_t k = 0; k < sz; ++k) val |= static_cast<uint32_t>(d[i + 1 + k]) << (8 * k);
        uint8_t type = (prefix >> 2) & 0x03;
        uint8_t tag = (prefix >> 4) & 0x0F;

        if (type == 0) {  // Main
            switch (tag) {
                case 0x8:  // Input
                    ++p.input_count;
                    p.input_report_size = report_size;
                    p.input_report_count = report_count;
                    if (depth <= 0) p.main_items_inside_collection = false;
                    break;
                case 0x9:  // Output
                    ++p.output_count;
                    p.output_report_size = report_size;
                    p.output_report_count = report_count;
                    if (depth <= 0) p.main_items_inside_collection = false;
                    break;
                case 0xB:  // Feature
                    ++p.feature_count;
                    break;
                case 0xA:  // Collection
                    ++p.collections_open;
                    if (p.collections_open == 1) {
                        p.collection_type = val;
                        p.top_usage = last_usage;
                        p.has_top_usage = have_usage;
                    }
                    ++depth;
                    if (depth > p.max_depth) p.max_depth = depth;
                    break;
                case 0xC:  // End Collection
                    ++p.collections_close;
                    --depth;
                    if (depth < 0) p.depth_negative = true;
                    break;
                default:
                    break;
            }
            // Локальные элементы действуют до ближайшего Main item.
            have_usage = false;
        } else if (type == 1) {  // Global
            switch (tag) {
                case 0x0:  // Usage Page
                    if (!p.has_usage_page) {
                        p.usage_page = val;
                        p.has_usage_page = true;
                    }
                    break;
                case 0x7: report_size = val; break;   // Report Size
                case 0x8:                              // Report ID
                    p.report_id = val;
                    ++p.report_id_count;
                    break;
                case 0x9: report_count = val; break;  // Report Count
                default: break;
            }
        } else if (type == 2) {  // Local
            if (tag == 0x0) {  // Usage
                last_usage = val;
                have_usage = true;
            }
        } else {  // reserved
            p.ok = false;
            return p;
        }
        i += 1 + sz;
    }
    return p;
}

}  // namespace

// Размеры репортов по умолчанию: IN 63, OUT (и внутренний буфер) 64.
static void test_desc_report_sizes_defaults() {
    TEST_ASSERT_EQUAL(63, AURA_INPUT_REPORT_SIZE);
    TEST_ASSERT_EQUAL(64, AURA_REPORT_SIZE);
    TEST_ASSERT_TRUE(AURA_INPUT_REPORT_SIZE <= AURA_REPORT_SIZE);
}

// Дескриптор побайтно совпадает с контрактом (при значениях config.h по умолчанию).
static void test_desc_exact_bytes() {
    const uint8_t expect[] = {
        0x06, 0x72, 0xFF,  // Usage Page (0xFF72)
        0x0A, 0xA1, 0x00,  // Usage (0x00A1)
        0xA1, 0x01,        // Collection (Application)
        0x85, 0xEC,        // Report ID (0xEC)
        0x15, 0x00,        // Logical Minimum (0)
        0x26, 0xFF, 0x00,  // Logical Maximum (255)
        0x75, 0x08,        // Report Size (8)
        0x95, 0x3F,        // Report Count (63)
        0x09, 0x01,        // Usage (1)
        0x81, 0x02,        // Input (Data, Var, Abs)
        0x95, 0x40,        // Report Count (64)
        0x09, 0x02,        // Usage (2)
        0x91, 0x02,        // Output (Data, Var, Abs)
        0xC0,              // End Collection
    };
    TEST_ASSERT_EQUAL_size_t(sizeof(expect), AURA_HID_REPORT_DESCRIPTOR_SIZE);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(expect, AURA_HID_REPORT_DESCRIPTOR, sizeof(expect));
}

// Структура дескриптора (разбор short items, независимо от порядка элементов).
static void test_desc_structure() {
    ParsedDescriptor p = parse(AURA_HID_REPORT_DESCRIPTOR, AURA_HID_REPORT_DESCRIPTOR_SIZE);
    TEST_ASSERT_TRUE_MESSAGE(p.ok, "дескриптор не разбирается как последовательность short items");

    TEST_ASSERT_TRUE(p.has_usage_page);
    TEST_ASSERT_EQUAL_HEX32(AURA_HID_USAGE_PAGE, p.usage_page);
    TEST_ASSERT_TRUE(p.has_top_usage);
    TEST_ASSERT_EQUAL_HEX32(AURA_HID_USAGE, p.top_usage);

    // Одна коллекция Application, открыта и закрыта.
    TEST_ASSERT_EQUAL(1, p.collections_open);
    TEST_ASSERT_EQUAL(1, p.collections_close);
    TEST_ASSERT_FALSE(p.depth_negative);
    TEST_ASSERT_EQUAL_HEX32(0x01, p.collection_type);

    TEST_ASSERT_EQUAL(1, p.report_id_count);
    TEST_ASSERT_EQUAL_HEX32(AURA_REPORT_ID, p.report_id);

    TEST_ASSERT_EQUAL(1, p.input_count);
    TEST_ASSERT_EQUAL(1, p.output_count);
    TEST_ASSERT_EQUAL(0, p.feature_count);
    TEST_ASSERT_TRUE(p.main_items_inside_collection);

    TEST_ASSERT_EQUAL_UINT32(8, p.input_report_size);
    TEST_ASSERT_EQUAL_UINT32(AURA_INPUT_REPORT_SIZE, p.input_report_count);
    TEST_ASSERT_EQUAL_UINT32(8, p.output_report_size);
    TEST_ASSERT_EQUAL_UINT32(AURA_REPORT_SIZE, p.output_report_count);
}

// Ответы 0x82 и 0xB0 не несут данных за пределами первых AURA_INPUT_REPORT_SIZE байт:
// усечение ответа до IN-репорта ничего не теряет.
static void test_desc_replies_fit_input_report() {
    const char* fws[] = {AURA_FW_VERSION, "0123456789ABCDEFGHIJ", ""};
    const uint8_t chans[] = {AURA_REPORTED_CHANNELS, 0, 1, 0xFF};
    const uint8_t cmds[] = {0x82, 0xB0};
    for (const char* fw : fws) {
        for (uint8_t ch : chans) {
            AuraProtocol p(fw, ch);
            for (uint8_t c : cmds) {
                uint8_t req[AURA_REPORT_SIZE], reply[AURA_REPORT_SIZE];
                std::memset(req, 0xFF, sizeof(req));  // мусор в запросе
                req[0] = c;
                std::memset(reply, 0xA5, sizeof(reply));
                TEST_ASSERT_TRUE(p.handle(req, reply));
                for (size_t i = AURA_INPUT_REPORT_SIZE; i < AURA_REPORT_SIZE; ++i)
                    TEST_ASSERT_EQUAL_HEX8(0, reply[i]);
            }
        }
    }
}

void run_descriptor_tests() {
    RUN_TEST(test_desc_report_sizes_defaults);
    RUN_TEST(test_desc_exact_bytes);
    RUN_TEST(test_desc_structure);
    RUN_TEST(test_desc_replies_fit_input_report);
}
