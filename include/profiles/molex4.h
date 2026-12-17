// Профиль сборки «molex4» (правка 3.4): 4 физических канала, питание лент и вентиляторов от Molex.
// Подключается через build_flags: -include include/profiles/molex4.h (раньше config.h, поэтому
// #ifndef в config.h эти значения не перекрывает). Только #define.
//
// Каналы:
//   0 (GP2) — лента 30 LED, модель тока 60 мА/LED -> 20 мА на цвет;
//   1 (GP3) — 3 x Arctic BioniX P14 A-RGB спереди, 3 x 16 = 48 LED;
//   2 (GP4) — 3 x Arctic BioniX P12 A-RGB снизу, 48 LED;
//   3 (GP5) — 1 x Arctic BioniX P14 A-RGB сзади, 16 LED.
// Arctic: 0,6 А при 5 В на вентилятор (16 LED) -> 37,5 мА/LED -> 12,5 мА на цвет, округлено до 13.
// Лимит 5000 мА: расчётно ~6 А на белом, Molex +5 В держит больше — запас.
#pragma once

#define AURA_PHYSICAL_CHANNELS 4
#define AURA_STRIP_LEDS_LIST {30, 48, 48, 16}
#define AURA_LED_MA_PER_COLOR_LIST {20, 13, 13, 13}
#define AURA_MAX_CURRENT_MA 5000
