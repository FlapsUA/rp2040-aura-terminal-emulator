// HID report descriptor эмулятора (контракт: docs/architecture.md, правка 2.1).
#include "aura_hid_descriptor.h"

static_assert((AURA_REPORT_SIZE) >= 1 && (AURA_REPORT_SIZE) <= 255, "Report Count кодируется одним байтом");
static_assert((AURA_INPUT_REPORT_SIZE) >= 1 && (AURA_INPUT_REPORT_SIZE) <= 255,
              "Report Count кодируется одним байтом");

// Байты (при значениях по умолчанию из config.h):
//   06 72 FF     Usage Page (0xFF72, vendor)
//   0A A1 00     Usage (0x00A1)               — 2-байтовая форма, подходит для любого значения
//   A1 01        Collection (Application)
//   85 EC          Report ID (0xEC)
//   15 00          Logical Minimum (0)
//   26 FF 00       Logical Maximum (255)
//   75 08          Report Size (8 бит)
//   95 3F          Report Count (63)
//   09 01          Usage (0x01)
//   81 02          Input (Data, Var, Abs)    — 63 байта device->host
//   95 40          Report Count (64)
//   09 02          Usage (0x02)
//   91 02          Output (Data, Var, Abs)   — 64 байта host->device
//   C0           End Collection
// Итого 30 байт.
extern const uint8_t AURA_HID_REPORT_DESCRIPTOR[] = {
    0x06, (AURA_HID_USAGE_PAGE) & 0xFF, ((AURA_HID_USAGE_PAGE) >> 8) & 0xFF,
    0x0A, (AURA_HID_USAGE) & 0xFF, ((AURA_HID_USAGE) >> 8) & 0xFF,
    0xA1, 0x01,
    0x85, (AURA_REPORT_ID) & 0xFF,
    0x15, 0x00,
    0x26, 0xFF, 0x00,
    0x75, 0x08,
    0x95, (AURA_INPUT_REPORT_SIZE) & 0xFF,
    0x09, 0x01,
    0x81, 0x02,
    0x95, (AURA_REPORT_SIZE) & 0xFF,
    0x09, 0x02,
    0x91, 0x02,
    0xC0,
};

extern const size_t AURA_HID_REPORT_DESCRIPTOR_SIZE = sizeof(AURA_HID_REPORT_DESCRIPTOR);
