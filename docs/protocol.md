# Протокол ASUS ROG Aura Terminal (по исходникам OpenRGB)

Источник: OpenRGB, коммит `6b681e3c3769755e20d0a89759abf38719d1d76f` (19.11.2026).
Все ссылки ниже ведут на этот коммит. База путей:
`Controllers/AsusAuraUSBController/AsusAuraUSBController/`.

[base]: https://gitlab.com/CalcProgrammer1/OpenRGB/-/blob/6b681e3c3769755e20d0a89759abf38719d1d76f/Controllers/AsusAuraUSBController/AsusAuraUSBController

Обозначения файлов:
- **USB.h / USB.cpp**: `AsusAuraUSBController.h/.cpp`, общий базовый класс (версия, таблица, Direct)
- **Addr.h / Addr.cpp**: `AsusAuraAddressableController.h/.cpp`, класс, который используется для Terminal
- **MB.h / MB.cpp**: `AsusAuraMainboardController.h/.cpp`, класс материнских плат. **Для Terminal не используется**
- **Detect.cpp**: `AsusAuraUSBControllerDetect.cpp`
- **RGBC.cpp / RGBC.h**: `RGBController_AsusAuraUSB.cpp/.h`

---

## 0. Расхождения с исходным описанием (верным считается OpenRGB)

| Пункт | Ваше описание | OpenRGB для Aura Terminal | Где |
|---|---|---|---|
| VID/PID | 0x0B05:0x1889 | **подтверждено**: 0x0B05:0x1889 | [Detect.cpp:21][d21], [:50][d50] |
| Репорт | 0xEC + 64 байта | **подтверждено**: буфер 65 байт, `[0]=0xEC` | [USB.cpp:72-88][u72] |
| Режим эффекта | 0x35 | **0x3B**. 0x35 используется только для материнских плат | [Addr.h:21][a21] / [MB.h:21][m21] |
| Цвета эффекта | отдельная команда 0x36 | **цвет передаётся внутри пакета 0x3B**. 0x36 используется только для плат | [Addr.cpp:79-90][a79] |
| Скорость эффекта | есть | **в протоколе OpenRGB скорости нет** | [Addr.cpp:60-96][a60] |
| Commit 0x3F | есть | **для Terminal OpenRGB его не шлёт** (`@save :x:`). 0x3F 0x55 используется только для плат | [RGBC.cpp:18][r18], [MB.cpp:227-247][m227] |
| Direct 0x40 | `[EC 40 ch\|0x80 start count RGB…]` | **подтверждено**, плюс флаг 0x10 (переполнение смещения) | [USB.cpp:148-212][u148] |
| Ответ на версию | — | `[1]==0x02`, строка в `[2..17]` | [USB.cpp:142-145][u142] |
| Ответ на таблицу | — | `[1]==0x30`, таблица в `[4..63]`, число каналов в `table[2]` | [USB.cpp:94-96][u94], [Addr.cpp:20][a20] |

---

## 1. Идентификация устройства

| Параметр | Значение | Источник |
|---|---|---|
| VID | `0x0B05` (ASUS) | [Detect.cpp:21][d21] |
| PID Aura Terminal | `0x1889` | [Detect.cpp:50][d50] |
| Имя в OpenRGB | `"ASUS ROG AURA Terminal"` (берётся из регистрации детектора, а не из USB-строки продукта) | [Detect.cpp:163][d163] |
| Класс-обработчик | `AuraAddressableController` | [Detect.cpp:61][d61] |
| Интерфейс / Usage Page | любые: `REGISTER_HID_DETECTOR` = `HID_INTERFACE_ANY, HID_USAGE_PAGE_ANY, HID_USAGE_ANY` | [Detect.cpp:163][d163], `DetectionManager.h:540` |
| Серийный номер | читается через `hid_get_serial_number_string`, используется только для отображения | [USB.cpp:47-58][u47] |

Для сравнения: у одной из плат (PID 0x19AF) явно указаны Usage Page `0xFF72`, Usage `0x00A1`
([Detect.cpp:156][d156]). Для Terminal OpenRGB ничего не требует.

> **TODO (нужен дамп):** точный HID report descriptor настоящего Terminal (Usage Page/Usage,
> есть ли Feature-репорты, совпадает ли Report ID у IN и OUT), строки Manufacturer/Product/Serial,
> bcdDevice. Для OpenRGB это не важно. Для Armoury Crate, скорее всего, важно.
> **Предварительный выбор для прошивки:** vendor-defined Usage Page `0xFF72`, Usage `0x00A1`;
> один Report ID `0xEC`; OUT-репорт 64 байта данных; IN-репорт 64 байта данных.

---

## 2. Формат репорта

- Хост всегда пишет 65 байт: `buf[0] = 0xEC` (Report ID), `buf[1]` = код команды, далее параметры.
  Неиспользуемые байты обнулены (`memset`): [USB.cpp:77-88][u72], [USB.cpp:177-202][u177], [Addr.cpp:74-95][a74].
- Хост читает ответ через `hid_read(dev, buf, 65)` **без таймаута** ([USB.cpp:89][u89], [:137][u137]).
  Значит, устройство **обязано** ответить на 0x82 и 0xB0, иначе OpenRGB зависнет на детекте.
- OpenRGB проверяет только `buf[1]` ответа, `buf[0]` не смотрит. Под Windows hidapi кладёт в `buf[0]`
  Report ID входящего репорта, поэтому ответ шлём с ID `0xEC`, а код ответа ставим в первый байт данных.
- Порядок при открытии устройства: сначала 0x82, потом 0xB0 ([USB.cpp:23-24][u23]).
  Каждая команда пишется и сразу читается. Лишние IN-репорты сбили бы эту пару «запрос–ответ»,
  поэтому устройство ничего не шлёт по своей инициативе.

---

## 3. Команды (хост → устройство)

Константы: [USB.h:44-55][h44], [Addr.h:19-22][a19].

| Код | Название в OpenRGB | Для Terminal | Ответ |
|---|---|---|---|
| `0x82` | `AURA_REQUEST_FIRMWARE_VERSION` | да | да (см. 4.1) |
| `0xB0` | `AURA_REQUEST_CONFIG_TABLE` | да | да (см. 4.2) |
| `0x3B` | `AURA_ADDRESSABLE_CONTROL_MODE_EFFECT` | да | нет |
| `0x40` | `AURA_CONTROL_MODE_DIRECT` | да | нет |
| `0x35` | `AURA_MAINBOARD_CONTROL_MODE_EFFECT` | нет, только платы ([MB.h:21][m21]) | нет |
| `0x36` | `AURA_MAINBOARD_CONTROL_MODE_EFFECT_COLOR` | нет, только платы ([MB.h:22][m21]) | нет |
| `0x3F` | `AURA_MAINBOARD_CONTROL_MODE_COMMIT` | нет, только платы ([MB.h:23][m21]) | нет |
| `0x52` | без имени, `SetGen1()` `[EC 52 53 00 01]` | нет, только платы ([MB.cpp:76-80][m76]) | нет |

Прошивка эмулятора принимает 0x35/0x36/0x3F/0x52 и пишет их в отладочный лог, но для
Terminal эти команды смысла не несут (см. TODO в разделе 7).

---

## 4. Ответы (устройство → хост)

### 4.1 Версия прошивки (запрос `EC 82`)

Запрос: `[0]=0xEC, [1]=0x82`, остальное нули ([USB.cpp:130-131][u130]).

| Байт ответа (hidapi) | Значение |
|---|---|
| `[0]` | Report ID `0xEC` (не проверяется) |
| `[1]` | **`0x02`**, признак корректного ответа ([USB.cpp:142][u142]) |
| `[2..17]` | ASCII-строка версии, 16 байт ([USB.cpp:144][u142]). `char version[16]` ([USB.h:111][h111]) |

Строка копируется в буфер из 16 байт без гарантии `\0`, и OpenRGB потом делает
`std::string(version)` ([USB.cpp:62][u62]). Поэтому строку берём **не длиннее 15 символов**,
а остаток заполняем нулями.

Строки, начинающиеся с `"AULA3-AR32"`, меняют нумерацию каналов, но только в классе плат
([MB.cpp:36][m36]). На Terminal это не влияет.

В вики OpenRGB, на странице именно об этом семействе контроллеров («X470 Addressable,
включая ROG Aura Terminal», PID 1872/1867/1889), пример строки такой: **`"AUTA0-S072-0101"`**
(`OpenRGB-Wiki/Device-Documentation/ASUS-Aura-Addressable-Header.md:22`, коммит вики `6cec44a`).
Префикс `AUTA` похож на «AUra Terminal A», у плат префикс `AULA` («AUra Lighting A»). Это догадка.
Строка длиной 15 символов, в буфер помещается. **Используем её по умолчанию** (`AURA_FW_VERSION` в `config.h`).

> **TODO (нужен дамп):** подтвердить, что это строка именно Terminal и именно той версии,
> которую ожидает Armoury Crate.

### 4.2 Таблица конфигурации (запрос `EC B0`)

Запрос: `[0]=0xEC, [1]=0xB0` ([USB.cpp:82-83][u82]).

| Байт ответа (hidapi) | Значение |
|---|---|
| `[0]` | Report ID `0xEC` |
| `[1]` | **`0x30`**, признак корректного ответа ([USB.cpp:94][u94]) |
| `[2..3]` | OpenRGB не использует. **TODO:** значение у настоящего устройства неизвестно, ставим `0x00` |
| `[4..63]` | `config_table[0..59]`, 60 байт ([USB.cpp:96][u94]) |

Какие поля таблицы читает OpenRGB:

| Индекс таблицы | Байт ответа | Смысл | Для Terminal | Источник |
|---|---|---|---|---|
| `table[0x02]` | `buf[6]` | **число адресных каналов** | **`4`** | [Addr.cpp:20][a20] |
| `table[0x1B]` | `buf[31]` | число LED на самой плате | не читается (только платы), ставим 0 | [MB.cpp:17][m17] |
| `table[0x1D]` | `buf[33]` | число обычных RGB-разъёмов | не читается (только платы), ставим 0 | [MB.cpp:18][m17] |

Остальные байты таблицы OpenRGB не читает (только логирует, [USB.cpp:100-109][u100]).
Если `buf[1] != 0x30`, устройство отбрасывается ([USB.cpp:111-115][u111]).

Для каждого канала `i = 0..table[2]-1` OpenRGB создаёт
`{effect_channel=0x01, direct_channel=i, num_leds=1, num_headers=0, ADDRESSABLE}` ([Addr.cpp:20-23][a20]).
`effect_channel` у Terminal не используется: в эффект-пакет идёт номер зоны (раздел 5).

> **TODO (нужен дамп):** полное содержимое таблицы у настоящего Terminal. OpenRGB хватает `buf[6]=4`.

---

## 5. Эффект (встроенный режим): команда `0x3B`

Формат пакета ([Addr.cpp:79-90][a79]):

| Байт | Значение |
|---|---|
| `[0]` | `0xEC` |
| `[1]` | `0x3B` |
| `[2]` | номер канала `0..3` (номер зоны OpenRGB, [Addr.cpp:50-57][a50], [RGBC.cpp:363][r363]) |
| `[3]` | `0x00` |
| `[4]` | номер режима (таблица ниже) |
| `[5]` | R |
| `[6]` | G |
| `[7]` | B |
| `[8..64]` | нули |

- Скорости, направления и второго цвета в протоколе OpenRGB нет. Цвет ровно один.
- Если у режима нет своего цвета (`MODE_COLORS_NONE`), OpenRGB шлёт `R=G=B=0` ([RGBC.cpp:348-357][r345]).
- OpenRGB шлёт 0x3B только для зон с `leds_count > 0` ([RGBC.cpp:359-365][r345]).
  По умолчанию размер зоны 0 ([RGBC.cpp:253-256][r253]), так что пользователь должен
  сначала задать размер зоны в OpenRGB (Resize Zone).
- При выборе Direct приходит `0x3B` с режимом `0xFF`. Перед первым Direct-кадром OpenRGB
  сам вызывает `DeviceUpdateMode()` ([RGBC.cpp:313-316][r311]).

### Номера режимов

Enum: [USB.h:20-42][h20]. Список режимов, которые OpenRGB предлагает для Terminal: [RGBC.cpp:39-185][r39].

| № | Константа | Имя в OpenRGB | Цвет | Реализуем на этапе 4 |
|---|---|---|---|---|
| 0 | `AURA_MODE_OFF` | Off | нет | **да** |
| 1 | `AURA_MODE_STATIC` | Static | 1 | **да** |
| 2 | `AURA_MODE_BREATHING` | Breathing | 1 | **да** |
| 3 | `AURA_MODE_FLASHING` | Flashing | 1 | по возможности |
| 4 | `AURA_MODE_SPECTRUM_CYCLE` | Spectrum Cycle | нет | **да** (= Color Cycle) |
| 5 | `AURA_MODE_RAINBOW` | Rainbow | нет | **да** |
| 6 | `AURA_MODE_SPECTRUM_CYCLE_BREATHING` | Spectrum Cycle Breathing | нет | по возможности |
| 7 | `AURA_MODE_CHASE_FADE` | Chase Fade | 1 | по возможности |
| 8 | `AURA_MODE_SPECTRUM_CYCLE_CHASE_FADE` | Spectrum Cycle Chase Fade | нет | по возможности |
| 9 | `AURA_MODE_CHASE` | Chase | 1 | по возможности |
| 10 | `AURA_MODE_SPECTRUM_CYCLE_CHASE` | Spectrum Cycle Chase | нет | по возможности |
| 11 | `AURA_MODE_SPECTRUM_CYCLE_WAVE` | Spectrum Cycle Wave | нет | по возможности |
| 12 | `AURA_MODE_CHASE_RAINBOW_PULSE` | Chase Rainbow Pulse | нет | по возможности |
| 13 | `AURA_MODE_RANDOM_FLICKER` | Random Flicker | нет | по возможности |
| 14 | `AURA_MODE_MUSIC` | (в списке OpenRGB нет) | — | нет |
| 16 | `AURA_MODE_GENTLE_TRANSITION` | Gentle Transition | нет | по возможности |
| 17 | `AURA_MODE_WAVE_PROPAGATION` | Wave Propagation | нет | по возможности |
| 18 | `AURA_MODE_WAVE_PROPAGATION_PAUSE` | Wave Propagation Pause | нет | по возможности |
| 19 | `AURA_MODE_RED_PULSE` | Red Pulse | нет | по возможности |
| 0xFF | `AURA_MODE_DIRECT` | Direct | по LED | **да** (этап 3) |

Неизвестные режимы прошивка обрабатывает как Static (TODO: согласовать).

---

## 6. Direct: команда `0x40`

Константы: `AURA_CONTROL_MODE_DIRECT=0x40`, `AURA_DIRECT_CMD_APPLY=0x80`,
`AURA_DIRECT_CMD_8BIT_OVERFLOW=0x10`, `LEDS_PER_PACKET=0x14` (20)
([USB.h:48][h44], [:53-54][h51], [:63][h63]). Алгоритм: [USB.cpp:148-212][u148].

| Байт | Значение |
|---|---|
| `[0]` | `0xEC` |
| `[1]` | `0x40` |
| `[2]` | `command` = `канал (0..3)` \| `0x80` (только в последнем пакете кадра) \| `0x10` (если смещение ≥ 256) |
| `[3]` | `leds_offset`, младшие 8 бит индекса первого LED в пакете |
| `[4]` | число LED в пакете, `1..20` |
| `[5 + 3k .. 7 + 3k]` | R, G, B светодиода `offset + k` |

Поведение OpenRGB (важно для приёмника):
- Кадр одного канала идёт пакетами по 20 LED, смещения 0, 20, 40, …; в последнем пакете
  `count = остаток`, и выставлен флаг 0x80 ([USB.cpp:161-172][u161]).
- Канал = `direct_channel` = номер зоны `0..3` ([Addr.cpp:31-38][a31]).
- Каналы отправляются **по очереди**, каждый со своим 0x80 ([RGBC.cpp:317-320][r311]).
  Значит, apply относится к одному каналу, а не ко всему кадру.
- Если `leds_count == 0`, пакетов нет совсем ([USB.cpp:161][u161]).
- Максимум LED на зону в OpenRGB: `AURA_ADDRESSABLE_MAX_LEDS = 500` ([RGBC.h:17][rh17]).
  У нас лимит `LEDS_PER_CHANNEL = 120`, всё сверх него прошивка отбрасывает.
- **Особенность флага 0x10:** после пересечения 256 OpenRGB ставит 0x10 и записывает
  `offset = configured − 256` ([USB.cpp:206-210][u206]). Полный индекс = `offset + (flag0x10 ? 256 : 0)`.
  Флаг «залипает» до конца кадра. Ещё одна тонкость: 0x10 ставится, уже когда `configured > 255`,
  то есть пакет со смещением 240 приходит ещё без флага (240 < 256, это верно). При 120 LED флаг
  не возникает, но прошивка его поддерживает.
- В Direct цвета не проходят через гамма-коррекцию и прочую обработку: порядок байтов R, G, B.

---

## 7. Сохранение (commit)

- В OpenRGB для `RGBController_AuraUSB` (а это класс Terminal) сохранение **не поддерживается**:
  `@save :x:` ([RGBC.cpp:18][r18]), `DeviceSaveMode` не переопределён.
- Команда `EC 3F 55` (`SendCommit`) отправляется только классом плат при «Save to device»
  ([MB.cpp:227-247][m227], `RGBController_AsusAuraMainboard.cpp:72-77`).

> **TODO (вопрос к вам):** как запускать сохранение во flash (этап 5), если OpenRGB никогда
> не шлёт commit для Terminal? Варианты:
> (а) принимать `EC 3F 55` как команду сохранения (её шлёт наш `aura_test.py`, а возможно, и Armoury Crate;
>     последнее надо проверить дампом);
> (б) автосохранение последнего встроенного режима через N секунд после изменения (OpenRGB тоже сработает);
> (в) оба варианта.

---

## 8. Что берём из исходного описания, хотя OpenRGB этого не содержит

| Пункт | Статус |
|---|---|
| Скорость эффекта | **В протоколе отсутствует.** Используем фиксированную скорость из `config.h`. TODO: если в дампе Armoury Crate найдётся байт скорости, добавим его |
| Отдельные цвета через 0x36 | Для Terminal отсутствует. Цвет берётся из `0x3B [5..7]` |
| Поведение при отсутствии пакетов | Протокол ничего не говорит. Держим последний кадр (по вашему ТЗ) |

---

## 9. Armoury Crate: что известно и чего нет

Публичных описаний того, как Armoury Crate общается с Aura Terminal, найти не удалось.
Проверены: исходники OpenRGB, вики OpenRGB (обе страницы Aura USB), блог inlart (X570, PID 18F3),
`purpl3F0x/hid_rgb_devices/aura_hid.hpp`, поиск по проектам-эмуляторам.
Ни в одном источнике нет захваченных пакетов Armoury Crate для PID 1889.

Чего не знаем и что может помешать Armoury Crate:
1. HID report descriptor, строки Manufacturer/Product/Serial, bcdDevice, состав интерфейсов
   (у настоящего устройства, скорее всего, только HID, без CDC).
2. Шлёт ли Armoury Crate что-то кроме 0x82/0xB0/0x3B/0x40: например, команды обновления
   прошивки, 0x35/0x36/0x3F как у плат, Feature-репорты.
3. Сколько каналов он ожидает в `table[2]`. У настоящего Terminal их 4.
4. Проверку версии прошивки: Armoury Crate может предложить «обновление» и попытаться прошить устройство.

Решения в прошивке, чтобы повысить шанс:
- По умолчанию USB-устройство **только HID**, без CDC. Отладочный лог идёт в UART; CDC включается `#define`.
- В таблице по умолчанию **4 канала**, как у настоящего Terminal (`AURA_REPORTED_CHANNELS`).
  Физически подключён один (`AURA_PHYSICAL_CHANNELS = 1`, GPIO 2); пакеты для каналов 1..3 принимаются и игнорируются.
- Все неизвестные команды принимаются молча, без ответа (ответ шлётся только на 0x82 и 0xB0),
  и пишутся в hex-лог. Этот лог плюс дамп USBPcap нужны, чтобы доработать совместимость.

> **TODO (нужен дамп USBPcap, лучше с настоящим Terminal под Armoury Crate):**
> пункты 1–4 выше. Без дампа работа с Armoury Crate не гарантирована.

**Обновление (22.11.2026).** Протокол Armoury Crate восстановлен по машинному коду его модулей Terminal,
см. [armoury_protocol.md](armoury_protocol.md). Итоги по пунктам выше:
1. Дескриптор: модули ищут устройство только по VID/PID и не проверяют Usage. Строки и bcdDevice не проверяются.
2. Служба подсветки шлёт `0x82`, `0xB0`, `0x3B`, `0x3C` (скорость эффекта) и `0x40`. Ответ нужен только на `0x82` и `0xB0`.
3. Число каналов Armoury Crate берёт как **popcount(`buf[7]`)** ответа `0xB0` (`table[3]`, битовая маска), а не `table[2]`.
   Нужно `0x1F`: 4 разъёма по 90 LED плюс канал логотипа на 1 LED.
4. Версия прошивки не проверяется, кнопка обновления в интерфейсе скрыта. «Требует обновления» при первом
   подключении означает, что на ПК не установлен модуль Terminal для самого Armoury Crate.
Проверено на железе: после этих правок Aura Sync управляет платой.

[d21]: https://gitlab.com/CalcProgrammer1/OpenRGB/-/blob/6b681e3c3769755e20d0a89759abf38719d1d76f/Controllers/AsusAuraUSBController/AsusAuraUSBController/AsusAuraUSBControllerDetect.cpp#L21
[d50]: https://gitlab.com/CalcProgrammer1/OpenRGB/-/blob/6b681e3c3769755e20d0a89759abf38719d1d76f/Controllers/AsusAuraUSBController/AsusAuraUSBController/AsusAuraUSBControllerDetect.cpp#L50
[d61]: https://gitlab.com/CalcProgrammer1/OpenRGB/-/blob/6b681e3c3769755e20d0a89759abf38719d1d76f/Controllers/AsusAuraUSBController/AsusAuraUSBController/AsusAuraUSBControllerDetect.cpp#L61
[d156]: https://gitlab.com/CalcProgrammer1/OpenRGB/-/blob/6b681e3c3769755e20d0a89759abf38719d1d76f/Controllers/AsusAuraUSBController/AsusAuraUSBController/AsusAuraUSBControllerDetect.cpp#L156
[d163]: https://gitlab.com/CalcProgrammer1/OpenRGB/-/blob/6b681e3c3769755e20d0a89759abf38719d1d76f/Controllers/AsusAuraUSBController/AsusAuraUSBController/AsusAuraUSBControllerDetect.cpp#L163
[h20]: https://gitlab.com/CalcProgrammer1/OpenRGB/-/blob/6b681e3c3769755e20d0a89759abf38719d1d76f/Controllers/AsusAuraUSBController/AsusAuraUSBController/AsusAuraUSBController.h#L20-42
[h44]: https://gitlab.com/CalcProgrammer1/OpenRGB/-/blob/6b681e3c3769755e20d0a89759abf38719d1d76f/Controllers/AsusAuraUSBController/AsusAuraUSBController/AsusAuraUSBController.h#L44-49
[h51]: https://gitlab.com/CalcProgrammer1/OpenRGB/-/blob/6b681e3c3769755e20d0a89759abf38719d1d76f/Controllers/AsusAuraUSBController/AsusAuraUSBController/AsusAuraUSBController.h#L51-55
[h63]: https://gitlab.com/CalcProgrammer1/OpenRGB/-/blob/6b681e3c3769755e20d0a89759abf38719d1d76f/Controllers/AsusAuraUSBController/AsusAuraUSBController/AsusAuraUSBController.h#L63
[h111]: https://gitlab.com/CalcProgrammer1/OpenRGB/-/blob/6b681e3c3769755e20d0a89759abf38719d1d76f/Controllers/AsusAuraUSBController/AsusAuraUSBController/AsusAuraUSBController.h#L111
[u23]: https://gitlab.com/CalcProgrammer1/OpenRGB/-/blob/6b681e3c3769755e20d0a89759abf38719d1d76f/Controllers/AsusAuraUSBController/AsusAuraUSBController/AsusAuraUSBController.cpp#L23-24
[u47]: https://gitlab.com/CalcProgrammer1/OpenRGB/-/blob/6b681e3c3769755e20d0a89759abf38719d1d76f/Controllers/AsusAuraUSBController/AsusAuraUSBController/AsusAuraUSBController.cpp#L47-58
[u62]: https://gitlab.com/CalcProgrammer1/OpenRGB/-/blob/6b681e3c3769755e20d0a89759abf38719d1d76f/Controllers/AsusAuraUSBController/AsusAuraUSBController/AsusAuraUSBController.cpp#L62
[u72]: https://gitlab.com/CalcProgrammer1/OpenRGB/-/blob/6b681e3c3769755e20d0a89759abf38719d1d76f/Controllers/AsusAuraUSBController/AsusAuraUSBController/AsusAuraUSBController.cpp#L72-88
[u82]: https://gitlab.com/CalcProgrammer1/OpenRGB/-/blob/6b681e3c3769755e20d0a89759abf38719d1d76f/Controllers/AsusAuraUSBController/AsusAuraUSBController/AsusAuraUSBController.cpp#L82-83
[u89]: https://gitlab.com/CalcProgrammer1/OpenRGB/-/blob/6b681e3c3769755e20d0a89759abf38719d1d76f/Controllers/AsusAuraUSBController/AsusAuraUSBController/AsusAuraUSBController.cpp#L89
[u94]: https://gitlab.com/CalcProgrammer1/OpenRGB/-/blob/6b681e3c3769755e20d0a89759abf38719d1d76f/Controllers/AsusAuraUSBController/AsusAuraUSBController/AsusAuraUSBController.cpp#L94-96
[u100]: https://gitlab.com/CalcProgrammer1/OpenRGB/-/blob/6b681e3c3769755e20d0a89759abf38719d1d76f/Controllers/AsusAuraUSBController/AsusAuraUSBController/AsusAuraUSBController.cpp#L100-109
[u111]: https://gitlab.com/CalcProgrammer1/OpenRGB/-/blob/6b681e3c3769755e20d0a89759abf38719d1d76f/Controllers/AsusAuraUSBController/AsusAuraUSBController/AsusAuraUSBController.cpp#L111-115
[u130]: https://gitlab.com/CalcProgrammer1/OpenRGB/-/blob/6b681e3c3769755e20d0a89759abf38719d1d76f/Controllers/AsusAuraUSBController/AsusAuraUSBController/AsusAuraUSBController.cpp#L130-131
[u137]: https://gitlab.com/CalcProgrammer1/OpenRGB/-/blob/6b681e3c3769755e20d0a89759abf38719d1d76f/Controllers/AsusAuraUSBController/AsusAuraUSBController/AsusAuraUSBController.cpp#L137
[u142]: https://gitlab.com/CalcProgrammer1/OpenRGB/-/blob/6b681e3c3769755e20d0a89759abf38719d1d76f/Controllers/AsusAuraUSBController/AsusAuraUSBController/AsusAuraUSBController.cpp#L142-145
[u148]: https://gitlab.com/CalcProgrammer1/OpenRGB/-/blob/6b681e3c3769755e20d0a89759abf38719d1d76f/Controllers/AsusAuraUSBController/AsusAuraUSBController/AsusAuraUSBController.cpp#L148-212
[u161]: https://gitlab.com/CalcProgrammer1/OpenRGB/-/blob/6b681e3c3769755e20d0a89759abf38719d1d76f/Controllers/AsusAuraUSBController/AsusAuraUSBController/AsusAuraUSBController.cpp#L161-172
[u177]: https://gitlab.com/CalcProgrammer1/OpenRGB/-/blob/6b681e3c3769755e20d0a89759abf38719d1d76f/Controllers/AsusAuraUSBController/AsusAuraUSBController/AsusAuraUSBController.cpp#L177-202
[u206]: https://gitlab.com/CalcProgrammer1/OpenRGB/-/blob/6b681e3c3769755e20d0a89759abf38719d1d76f/Controllers/AsusAuraUSBController/AsusAuraUSBController/AsusAuraUSBController.cpp#L206-210
[a19]: https://gitlab.com/CalcProgrammer1/OpenRGB/-/blob/6b681e3c3769755e20d0a89759abf38719d1d76f/Controllers/AsusAuraUSBController/AsusAuraUSBController/AsusAuraAddressableController.h#L19-22
[a21]: https://gitlab.com/CalcProgrammer1/OpenRGB/-/blob/6b681e3c3769755e20d0a89759abf38719d1d76f/Controllers/AsusAuraUSBController/AsusAuraUSBController/AsusAuraAddressableController.h#L21
[a20]: https://gitlab.com/CalcProgrammer1/OpenRGB/-/blob/6b681e3c3769755e20d0a89759abf38719d1d76f/Controllers/AsusAuraUSBController/AsusAuraUSBController/AsusAuraAddressableController.cpp#L20-23
[a31]: https://gitlab.com/CalcProgrammer1/OpenRGB/-/blob/6b681e3c3769755e20d0a89759abf38719d1d76f/Controllers/AsusAuraUSBController/AsusAuraUSBController/AsusAuraAddressableController.cpp#L31-38
[a50]: https://gitlab.com/CalcProgrammer1/OpenRGB/-/blob/6b681e3c3769755e20d0a89759abf38719d1d76f/Controllers/AsusAuraUSBController/AsusAuraUSBController/AsusAuraAddressableController.cpp#L50-57
[a60]: https://gitlab.com/CalcProgrammer1/OpenRGB/-/blob/6b681e3c3769755e20d0a89759abf38719d1d76f/Controllers/AsusAuraUSBController/AsusAuraUSBController/AsusAuraAddressableController.cpp#L60-96
[a74]: https://gitlab.com/CalcProgrammer1/OpenRGB/-/blob/6b681e3c3769755e20d0a89759abf38719d1d76f/Controllers/AsusAuraUSBController/AsusAuraUSBController/AsusAuraAddressableController.cpp#L74-95
[a79]: https://gitlab.com/CalcProgrammer1/OpenRGB/-/blob/6b681e3c3769755e20d0a89759abf38719d1d76f/Controllers/AsusAuraUSBController/AsusAuraUSBController/AsusAuraAddressableController.cpp#L79-90
[m17]: https://gitlab.com/CalcProgrammer1/OpenRGB/-/blob/6b681e3c3769755e20d0a89759abf38719d1d76f/Controllers/AsusAuraUSBController/AsusAuraUSBController/AsusAuraMainboardController.cpp#L17-19
[m21]: https://gitlab.com/CalcProgrammer1/OpenRGB/-/blob/6b681e3c3769755e20d0a89759abf38719d1d76f/Controllers/AsusAuraUSBController/AsusAuraUSBController/AsusAuraMainboardController.h#L19-24
[m36]: https://gitlab.com/CalcProgrammer1/OpenRGB/-/blob/6b681e3c3769755e20d0a89759abf38719d1d76f/Controllers/AsusAuraUSBController/AsusAuraUSBController/AsusAuraMainboardController.cpp#L36
[m76]: https://gitlab.com/CalcProgrammer1/OpenRGB/-/blob/6b681e3c3769755e20d0a89759abf38719d1d76f/Controllers/AsusAuraUSBController/AsusAuraUSBController/AsusAuraMainboardController.cpp#L76-80
[m227]: https://gitlab.com/CalcProgrammer1/OpenRGB/-/blob/6b681e3c3769755e20d0a89759abf38719d1d76f/Controllers/AsusAuraUSBController/AsusAuraUSBController/AsusAuraMainboardController.cpp#L227-247
[r18]: https://gitlab.com/CalcProgrammer1/OpenRGB/-/blob/6b681e3c3769755e20d0a89759abf38719d1d76f/Controllers/AsusAuraUSBController/AsusAuraUSBController/RGBController_AsusAuraUSB.cpp#L14-24
[r39]: https://gitlab.com/CalcProgrammer1/OpenRGB/-/blob/6b681e3c3769755e20d0a89759abf38719d1d76f/Controllers/AsusAuraUSBController/AsusAuraUSBController/RGBController_AsusAuraUSB.cpp#L39-185
[r253]: https://gitlab.com/CalcProgrammer1/OpenRGB/-/blob/6b681e3c3769755e20d0a89759abf38719d1d76f/Controllers/AsusAuraUSBController/AsusAuraUSBController/RGBController_AsusAuraUSB.cpp#L253-256
[r311]: https://gitlab.com/CalcProgrammer1/OpenRGB/-/blob/6b681e3c3769755e20d0a89759abf38719d1d76f/Controllers/AsusAuraUSBController/AsusAuraUSBController/RGBController_AsusAuraUSB.cpp#L311-321
[r345]: https://gitlab.com/CalcProgrammer1/OpenRGB/-/blob/6b681e3c3769755e20d0a89759abf38719d1d76f/Controllers/AsusAuraUSBController/AsusAuraUSBController/RGBController_AsusAuraUSB.cpp#L345-366
[r363]: https://gitlab.com/CalcProgrammer1/OpenRGB/-/blob/6b681e3c3769755e20d0a89759abf38719d1d76f/Controllers/AsusAuraUSBController/AsusAuraUSBController/RGBController_AsusAuraUSB.cpp#L363
[rh17]: https://gitlab.com/CalcProgrammer1/OpenRGB/-/blob/6b681e3c3769755e20d0a89759abf38719d1d76f/Controllers/AsusAuraUSBController/AsusAuraUSBController/RGBController_AsusAuraUSB.h#L17
