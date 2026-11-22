// HID report descriptor эмулятора (контракт: docs/architecture.md, правка 2.1).
// Чистый C++17: без Arduino и TinyUSB.
#pragma once

#include <cstddef>
#include <cstdint>

#include "config.h"

// Vendor-defined, один Report ID (AURA_REPORT_ID), Input AURA_INPUT_REPORT_SIZE (63) байт,
// Output AURA_REPORT_SIZE (64) байт. Значения Usage Page/Usage/ID берутся из config.h.
extern const uint8_t AURA_HID_REPORT_DESCRIPTOR[];
extern const size_t AURA_HID_REPORT_DESCRIPTOR_SIZE;
