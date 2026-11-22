#!/usr/bin/env python3
"""Проверка эмулятора ASUS ROG Aura Terminal с ПК (контракт: docs/architecture.md, раздел 14).

Требуется Python 3 и пакет hidapi (cython-hidapi): pip install hidapi

Примеры:
    python tools/aura_test.py info
    python tools/aura_test.py fill 255 0 0 --channel 0
    python tools/aura_test.py rainbow --fps 60 --leds 120 --seconds 10
    python tools/aura_test.py chase --seconds 5
    python tools/aura_test.py effect 1 0 255 0 --channel 0
    python tools/aura_test.py readback --channel 0      (нужна прошивка env:yd_rp2040_dev)

Пакеты строятся так же, как в OpenRGB (protocol.md, раздел 6): 65 байт, buf[0] = 0xEC (Report ID),
Direct-кадр — пакетами по 20 LED, флаг apply (0x80) только в последнем пакете кадра.
"""

import argparse
import colorsys
import sys
import time

try:
    import hid  # cython-hidapi
except ImportError:  # pragma: no cover - понятное сообщение вместо трассировки
    sys.exit("Не найден модуль hid: установите пакет hidapi (pip install hidapi)")

# ---------------- Константы протокола (protocol.md) ----------------
VID = 0x0B05
PID = 0x1889
USAGE_PAGE = 0xFF72      # предположение, см. config.h
REPORT_ID = 0xEC
REPORT_LEN = 65          # Report ID + 64 байта данных — столько пишет OpenRGB

CMD_FIRMWARE_VERSION = 0x82
CMD_CONFIG_TABLE = 0xB0
CMD_EFFECT = 0x3B
CMD_DIRECT = 0x40
CMD_DEBUG_READBACK = 0xDB   # только прошивка с AURA_DEBUG_READBACK=1

REPLY_FIRMWARE = 0x02
REPLY_CONFIG_TABLE = 0x30

DIRECT_APPLY = 0x80
DIRECT_OVERFLOW = 0x10
LEDS_PER_PACKET = 20
READBACK_LEDS_PER_REPLY = 19

MODE_DIRECT = 0xFF
MAX_CHANNEL = 4          # 0..3 — разъёмы, 4 — канал логотипа (правка 3.1, AURA_TOTAL_CHANNELS = 5)

# Таймаут ожидания ответа, мс. В cython-hidapi read(n, 0) блокирует навсегда,
# поэтому всегда передаём положительный таймаут.
READ_TIMEOUT_MS = 500


# ---------------- Работа с устройством ----------------
def open_device(path=None):
    """Открыть HID-интерфейс эмулятора. Если интерфейсов несколько — берём с vendor Usage Page."""
    dev = hid.device()
    if path is not None:
        dev.open_path(path.encode() if isinstance(path, str) else path)
        return dev

    infos = hid.enumerate(VID, PID)
    if not infos:
        sys.exit(f"Устройство {VID:04X}:{PID:04X} не найдено")
    # usage_page доступен на Windows и macOS; на Linux (hidraw) он может быть 0
    preferred = [i for i in infos if i.get("usage_page") == USAGE_PAGE]
    info = (preferred or infos)[0]
    dev.open_path(info["path"])
    return dev


def hexs(data):
    return " ".join(f"{b:02X}" for b in data)


def write_packet(dev, payload):
    """payload — байты данных без Report ID (payload[0] = команда); дополняется нулями до 64."""
    if len(payload) > REPORT_LEN - 1:
        raise ValueError("пакет длиннее 64 байт")
    buf = bytes([REPORT_ID]) + bytes(payload) + bytes(REPORT_LEN - 1 - len(payload))
    written = dev.write(buf)
    if written < 0:
        raise IOError("ошибка записи в устройство")


def flush_input(dev):
    """Выбросить непрочитанные IN-репорты, чтобы не спутать старый ответ с новым."""
    # Неблокирующий режим: read() сразу возвращает пустой список, если данных нет
    # (без пустого ожидания по таймауту; read(n, 0) в cython-hidapi блокировал бы навсегда)
    dev.set_nonblocking(1)
    try:
        while dev.read(REPORT_LEN):
            pass
    finally:
        dev.set_nonblocking(0)


def read_reply(dev, timeout_ms=READ_TIMEOUT_MS):
    """Прочитать ответ и вернуть данные без Report ID (data[0] = код ответа) или None по таймауту.

    hidapi на Windows кладёт Report ID первым байтом, на других ОС — зависит от бэкенда.
    Коды ответов (0x02, 0x30, 0xDB) никогда не равны 0xEC, поэтому ID легко отличить.
    """
    data = dev.read(REPORT_LEN, timeout_ms)
    if not data:
        return None
    if data[0] == REPORT_ID:
        data = data[1:]
    return bytes(data)


def request(dev, payload, expect):
    """Отправить запрос и дождаться ответа с кодом expect."""
    flush_input(dev)
    write_packet(dev, payload)
    reply = read_reply(dev)
    if reply is None:
        raise TimeoutError(f"нет ответа на команду 0x{payload[0]:02X}")
    if reply[0] != expect:
        raise RuntimeError(f"неожиданный ответ на 0x{payload[0]:02X}: {hexs(reply)}")
    return reply


# ---------------- Пакеты ----------------
def send_effect(dev, channel, mode, r=0, g=0, b=0):
    """0x3B: buf = EC 3B канал 00 режим R G B (protocol.md, раздел 5)."""
    write_packet(dev, [CMD_EFFECT, channel & 0xFF, 0x00, mode & 0xFF, r & 0xFF, g & 0xFF, b & 0xFF])


def send_direct_frame(dev, channel, colors):
    """0x40: кадр одного канала пакетами по 20 LED, apply в последнем (как OpenRGB).

    colors — список (R, G, B). Для индекса >= 256 ставится флаг 0x10 и смещение - 256.
    """
    total = len(colors)
    if total == 0:
        return  # OpenRGB при нуле LED не шлёт ничего
    for start in range(0, total, LEDS_PER_PACKET):
        count = min(LEDS_PER_PACKET, total - start)
        cmd = channel & 0x0F
        offset = start
        if start >= 256:
            cmd |= DIRECT_OVERFLOW
            offset = start - 256
        if start + count >= total:
            cmd |= DIRECT_APPLY
        payload = [CMD_DIRECT, cmd, offset & 0xFF, count]
        for r, g, b in colors[start:start + count]:
            payload += [r & 0xFF, g & 0xFF, b & 0xFF]
        write_packet(dev, payload)


def enter_direct(dev, channel):
    """Перед первым Direct-кадром OpenRGB шлёт 0x3B с режимом 0xFF (protocol.md, раздел 5)."""
    send_effect(dev, channel, MODE_DIRECT)


def animate(dev, args, frame_fn):
    """Крутить анимацию с частотой args.fps; args.seconds <= 0 — до Ctrl+C."""
    if args.leds <= 0:
        sys.exit("для анимации нужно --leds > 0")
    enter_direct(dev, args.channel)
    period = 1.0 / args.fps if args.fps > 0 else 0.0
    t_start = time.perf_counter()
    next_t = t_start
    frames = 0
    try:
        while args.seconds <= 0 or time.perf_counter() - t_start < args.seconds:
            send_direct_frame(dev, args.channel, frame_fn(frames, args.leds))
            frames += 1
            next_t += period
            delay = next_t - time.perf_counter()
            if delay > 0:
                time.sleep(delay)
            else:
                next_t = time.perf_counter()  # не успеваем — не копим отставание
    except KeyboardInterrupt:
        pass
    elapsed = time.perf_counter() - t_start
    print(f"кадров: {frames}, за {elapsed:.1f} с, {frames / elapsed if elapsed else 0:.1f} к/с")


# ---------------- Подкоманды ----------------
def cmd_info(dev, args):
    fw = request(dev, [CMD_FIRMWARE_VERSION], REPLY_FIRMWARE)
    version = fw[1:17].split(b"\x00", 1)[0].decode("ascii", errors="replace")
    print(f"версия прошивки: {version!r}")
    print(f"  ответ 0x82: {hexs(fw)}")

    table = request(dev, [CMD_CONFIG_TABLE], REPLY_CONFIG_TABLE)
    cfg = table[3:63]   # data[3..62] = buf[4..63] = таблица 60 байт
    print(f"каналов (table[2], OpenRGB): {cfg[2]}")
    mask = cfg[3]
    print(f"маска каналов (table[3], Armoury Crate): 0x{mask:02X} -> {bin(mask).count('1')} каналов")
    print(f"LED на канал (table[6..7]): {((cfg[6] & 0x0F) << 8) | cfg[7]}")
    print(f"  таблица: {hexs(cfg)}")
    print(f"  ответ 0xB0: {hexs(table)}")


def cmd_fill(dev, args):
    enter_direct(dev, args.channel)
    send_direct_frame(dev, args.channel, [(args.r, args.g, args.b)] * args.leds)
    print(f"канал {args.channel}: {args.leds} LED = ({args.r}, {args.g}, {args.b})")


def cmd_chase(dev, args):
    color = (args.r, args.g, args.b)

    def frame(n, leds):
        pos = n % leds
        return [color if i == pos else (0, 0, 0) for i in range(leds)]

    animate(dev, args, frame)


def cmd_rainbow(dev, args):
    def frame(n, leds):
        out = []
        for i in range(leds):
            hue = ((i / leds) + n / 120.0) % 1.0
            r, g, b = colorsys.hsv_to_rgb(hue, 1.0, 1.0)
            out.append((int(r * 255), int(g * 255), int(b * 255)))
        return out

    animate(dev, args, frame)


def cmd_effect(dev, args):
    send_effect(dev, args.channel, args.mode, args.r, args.g, args.b)
    print(f"канал {args.channel}: режим {args.mode} цвет ({args.r}, {args.g}, {args.b})")


def cmd_readback(dev, args):
    """0xDB: запрос EC DB канал смещение_lo смещение_hi; ответ — до 19 LED из применённого кадра."""
    colors = []
    mode = None
    offset = 0
    while offset < args.leds:
        payload = [CMD_DEBUG_READBACK, args.channel & 0xFF, offset & 0xFF, (offset >> 8) & 0xFF]
        try:
            reply = request(dev, payload, CMD_DEBUG_READBACK)
        except TimeoutError:
            sys.exit("нет ответа на 0xDB: нужна прошивка с AURA_DEBUG_READBACK=1 (env:yd_rp2040_dev)")
        mode = reply[4]
        n = reply[5]
        if n == 0:
            break
        data = reply[6:6 + 3 * n]
        colors += [tuple(data[i:i + 3]) for i in range(0, len(data), 3)]
        offset += n
    colors = colors[:args.leds]
    mode_str = "Direct" if mode == MODE_DIRECT else str(mode)
    print(f"канал {args.channel}: режим {mode_str}, прочитано LED: {len(colors)}")
    for i in range(0, len(colors), 8):
        row = "  ".join(f"{r:3d},{g:3d},{b:3d}" for r, g, b in colors[i:i + 8])
        print(f"  [{i:3d}] {row}")


# ---------------- Аргументы ----------------
def byte_value(text):
    v = int(text, 0)
    if not 0 <= v <= 255:
        raise argparse.ArgumentTypeError("значение должно быть 0..255")
    return v


def build_parser():
    p = argparse.ArgumentParser(description="Проверка эмулятора ASUS ROG Aura Terminal (hidapi)")
    p.add_argument("--path", help="путь HID-устройства (по умолчанию ищется по VID/PID)")
    sub = p.add_subparsers(dest="command", required=True)

    def common(sp, anim=False):
        sp.add_argument("--channel", type=int, default=0, help="канал 0..4: 0..3 — разъёмы, 4 — логотип (по умолчанию 0)")
        sp.add_argument("--leds", type=int, default=120, help="число LED в кадре (по умолчанию 120)")
        if anim:
            sp.add_argument("--fps", type=float, default=60.0, help="кадров в секунду (по умолчанию 60)")
            sp.add_argument("--seconds", type=float, default=10.0,
                            help="длительность, с; 0 — до Ctrl+C (по умолчанию 10)")

    sp = sub.add_parser("info", help="версия прошивки и таблица конфигурации (0x82, 0xB0)")
    sp.set_defaults(func=cmd_info)

    sp = sub.add_parser("fill", help="один Direct-кадр одним цветом")
    sp.add_argument("r", type=byte_value)
    sp.add_argument("g", type=byte_value)
    sp.add_argument("b", type=byte_value)
    common(sp)
    sp.set_defaults(func=cmd_fill)

    sp = sub.add_parser("chase", help="бегущая точка (Direct)")
    sp.add_argument("--color", nargs=3, type=byte_value, metavar=("R", "G", "B"), default=(255, 255, 255))
    common(sp, anim=True)
    sp.set_defaults(func=cmd_chase)

    sp = sub.add_parser("rainbow", help="бегущая радуга (Direct)")
    common(sp, anim=True)
    sp.set_defaults(func=cmd_rainbow)

    sp = sub.add_parser("effect", help="встроенный режим (0x3B)")
    sp.add_argument("mode", type=lambda s: int(s, 0), help="номер режима (protocol.md, раздел 5); 0xFF = Direct")
    sp.add_argument("rgb", nargs="*", type=byte_value, metavar="R G B", help="цвет (по умолчанию 0 0 0)")
    sp.add_argument("--channel", type=int, default=0, help="канал 0..4: 0..3 — разъёмы, 4 — логотип (по умолчанию 0)")
    sp.set_defaults(func=cmd_effect)

    sp = sub.add_parser("readback", help="прочитать применённый кадр (0xDB, только dev-прошивка)")
    common(sp)
    sp.set_defaults(func=cmd_readback)

    return p


def setup_console():
    """Вывод кириллицы без «кракозябр»: принудительно UTF-8 для stdout/stderr.

    В настоящей консоли Windows Python 3.6+ пишет через WriteConsoleW (Unicode) и кодировка
    не важна; при перенаправлении в файл/канал по умолчанию была бы ANSI-кодовая страница (cp1251),
    поэтому явно переключаем на UTF-8. errors="replace" — чтобы вывод никогда не падал.
    """
    for stream in (sys.stdout, sys.stderr):
        try:
            stream.reconfigure(encoding="utf-8", errors="replace")
        except (AttributeError, ValueError):
            pass


def main():
    setup_console()
    args = build_parser().parse_args()

    if args.command == "effect":
        if len(args.rgb) not in (0, 3):
            sys.exit("effect: цвет задаётся тремя числами R G B")
        args.r, args.g, args.b = args.rgb if args.rgb else (0, 0, 0)
    if args.command == "chase":
        args.r, args.g, args.b = args.color
    if hasattr(args, "channel") and not 0 <= args.channel <= MAX_CHANNEL:
        sys.exit(f"канал должен быть 0..{MAX_CHANNEL}")
    if hasattr(args, "leds") and args.leds < 0:
        sys.exit("--leds не может быть отрицательным")

    dev = open_device(args.path)
    try:
        args.func(dev, args)
    except (TimeoutError, RuntimeError, IOError) as e:
        sys.exit(f"ошибка: {e}")
    finally:
        dev.close()


if __name__ == "__main__":
    main()
