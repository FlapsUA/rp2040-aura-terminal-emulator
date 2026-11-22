# Сторонние компоненты

## pico-examples: PIO-программа WS2812

`src/ws2812.pio` написана по образцу `pio/ws2812/ws2812.pio` из
[raspberrypi/pico-examples](https://github.com/raspberrypi/pico-examples).

```
Copyright (c) 2020 Raspberry Pi (Trading) Ltd.

SPDX-License-Identifier: BSD-3-Clause
```

## Зависимости сборки (не входят в репозиторий)

- [Arduino-Pico](https://github.com/earlephilhower/arduino-pico) (LGPL-2.1) и Adafruit TinyUSB (MIT): подключаются PlatformIO.
- [Unity](https://github.com/ThrowTheSwitch/Unity) (MIT): юнит-тесты.

## OpenRGB

Код OpenRGB в проект не входит. Протокол описан по его исходникам (GPL-2.0-or-later),
со ссылками на конкретные строки, см. `docs/protocol.md`.
