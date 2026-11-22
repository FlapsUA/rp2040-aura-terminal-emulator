// Точка входа Unity-тестов для lib/aura_core (pio test -e native).
// Тесты написаны по контракту docs/architecture.md (разделы 2–6), без опоры на реализацию.
#include <unity.h>

#include "test_groups.h"

void setUp() {}
void tearDown() {}

int main(int, char**) {
    UNITY_BEGIN();
    run_config_tests();
    run_normalize_tests();
    run_queue_tests();
    run_protocol_tests();
    run_hex_tests();
    run_descriptor_tests();
    run_light_tests();
    run_render_tests();
    run_protocol_stage3_tests();
    return UNITY_END();
}
