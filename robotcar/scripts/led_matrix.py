#!/usr/bin/env python3
"""Подбор ориентации матрицы TM1637 — показывает смайлик с разными трансформациями.

Запуск: sudo python3 scripts/led_matrix.py <rotate90> <mirrorH> <mirrorV> <offsetCols>
  Например: sudo python3 scripts/led_matrix.py 1 0 0 0
"""
import ctypes
import sys

SCLK = 4
DIO = 14

SMILEY = [
    0x3C, 0x42, 0xA5, 0x81, 0xA5, 0x99, 0x42, 0x3C,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
]

lib = ctypes.CDLL("libpigpio.so")
lib.gpioInitialise.restype = ctypes.c_int
lib.gpioSetMode.argtypes = [ctypes.c_uint, ctypes.c_uint]
lib.gpioWrite.argtypes = [ctypes.c_uint, ctypes.c_uint]


def nop():
    pass


def start():
    lib.gpioWrite(DIO, 1)
    lib.gpioWrite(SCLK, 1)
    lib.gpioWrite(DIO, 0)
    lib.gpioWrite(SCLK, 0)


def end():
    lib.gpioWrite(SCLK, 0)
    lib.gpioWrite(DIO, 0)
    lib.gpioWrite(SCLK, 1)
    lib.gpioWrite(DIO, 1)


def send_byte(b):
    for i in range(8):
        lib.gpioWrite(DIO, (b >> i) & 1)
        lib.gpioWrite(SCLK, 1)
        lib.gpioWrite(SCLK, 0)


def display(pattern):
    start()
    send_byte(0x40)
    end()
    start()
    send_byte(0xC0)
    for b in pattern:
        send_byte(b)
    end()
    start()
    send_byte(0x8A)
    end()


def get_bit(m, half, col, row):
    return (m[half * 8 + col] >> row) & 1


def set_bit(m, half, col, row):
    m[half * 8 + col] |= 1 << row


def transform(pattern, rot90, mh, mv, offset):
    a = list(pattern)
    if rot90:
        b = [0] * 16
        for half in range(2):
            for col in range(8):
                for row in range(8):
                    if get_bit(a, half, col, row):
                        set_bit(b, half, 7 - row, col)
        a = b
    if mh:
        b = [0] * 16
        for half in range(2):
            for col in range(8):
                for row in range(8):
                    if get_bit(a, half, col, row):
                        set_bit(b, half, 7 - col, row)
        a = b
    if mv:
        b = [0] * 16
        for half in range(2):
            for col in range(8):
                for row in range(8):
                    if get_bit(a, half, col, row):
                        set_bit(b, half, col, 7 - row)
        a = b
    out = [0] * 16
    for half in range(2):
        for col in range(8):
            dst = col + offset
            if 0 <= dst < 8:
                out[half * 8 + dst] = a[half * 8 + col]
    return out


def main():
    rc = lib.gpioInitialise()
    if rc < 0:
        print(f"gpioInitialise вернул {rc}")
        sys.exit(1)

    lib.gpioSetMode(SCLK, 1)
    lib.gpioSetMode(DIO, 1)
    lib.gpioWrite(SCLK, 1)
    lib.gpioWrite(DIO, 1)

    if len(sys.argv) == 5:
        rot90 = int(sys.argv[1])
        mh = int(sys.argv[2])
        mv = int(sys.argv[3])
        offset = int(sys.argv[4])
        display(transform(SMILEY, rot90, mh, mv, offset))
        print(f"rot90={rot90} mirrorH={mh} mirrorV={mv} offset={offset}")
        print("Впишите эти значения в config.json -> ledMatrix")
        return

    print("Без аргументов показываю смайлик как есть (без трансформации).")
    print("Формат: sudo python3 scripts/led_matrix.py <rot90> <mirrorH> <mirrorV> <offset>")
    print()
    print("Переберите варианты, пока смайлик не встанет ровно по центру:")
    print("  sudo python3 scripts/led_matrix.py 1 0 0 0")
    print("  sudo python3 scripts/led_matrix.py 0 1 0 0")
    print("  sudo python3 scripts/led_matrix.py 0 0 1 0")
    print("  sudo python3 scripts/led_matrix.py 1 0 0 -2")
    print("  sudo python3 scripts/led_matrix.py 1 0 0 2")
    print()
    display(transform(SMILEY, 1, 0, 0, 0))
    print("Сейчас показан вариант rot90=1 mirrorH=0 mirrorV=0 offset=0")


if __name__ == "__main__":
    main()
