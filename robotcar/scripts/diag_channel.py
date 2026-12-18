#!/usr/bin/env python3
"""Определяет, где неисправность: в моторе или в канале платы.

Правое переднее крутится только вперёд. Есть две возможности:
  - неисправен мотор
  - неисправен канал платы (обрыв на G25)

Чтобы различить, поменяйте моторы правого переднего и правого заднего
местами в разъёмах и запустите скрипт повторно.

Если после перестановки неисправность осталась на том же канале —
виновата плата. Если ушла вместе с мотором — виноват мотор.

Запуск (робот на полу, колёса свободны):
    sudo python3 scripts/diag_channel.py
"""
import ctypes
import sys
import time

CHANNELS = [
    ("левое переднее  ", 20, 21, 0),
    ("левое заднее    ", 22, 23, 1),
    ("правое переднее ", 24, 25, 12),
    ("правое заднее   ", 26, 27, 13),
]

DUTY = 40
DURATION = 1.5

lib = ctypes.CDLL("libpigpio.so")
lib.gpioInitialise.restype = ctypes.c_int
lib.gpioSetMode.argtypes = [ctypes.c_uint, ctypes.c_uint]
lib.gpioWrite.argtypes = [ctypes.c_uint, ctypes.c_uint]
lib.gpioPWM.argtypes = [ctypes.c_uint, ctypes.c_uint]
lib.gpioSetPWMfrequency.argtypes = [ctypes.c_uint, ctypes.c_uint]
lib.gpioSetPWMrange.argtypes = [ctypes.c_uint, ctypes.c_uint]


def stop(in1, in2, pwm):
    lib.gpioPWM(pwm, 0)
    lib.gpioWrite(in1, 0)
    lib.gpioWrite(in2, 0)


def test(in1, in2, pwm, forward):
    lib.gpioWrite(in1, 1 if forward else 0)
    lib.gpioWrite(in2, 0 if forward else 1)
    lib.gpioPWM(pwm, DUTY)
    time.sleep(DURATION)
    stop(in1, in2, pwm)


def main():
    rc = lib.gpioInitialise()
    if rc < 0:
        print(f"gpioInitialise вернул {rc}")
        print("Остановите демон: sudo systemctl stop pigpiod")
        sys.exit(1)

    for _, in1, in2, pwm in CHANNELS:
        for pin in (in1, in2, pwm):
            lib.gpioSetMode(pin, 1)
        lib.gpioSetPWMfrequency(pwm, 100)
        lib.gpioSetPWMrange(pwm, 100)

    print("=" * 66)
    print(f"Тест каналов в обе стороны, duty={DUTY}, по {DURATION} сек")
    print("=" * 66)
    print()

    for name, in1, in2, pwm in CHANNELS:
        print(f"{name}  IN1=BCM {in1}  IN2=BCM {in2}  PWM=BCM {pwm}")
        for forward in (True, False):
            label = "ВПЕРЁД" if forward else "НАЗАД "
            print(f"    {label} ... ", end="", flush=True)
            time.sleep(0.4)
            test(in1, in2, pwm, forward)
            print("стоп")
            time.sleep(0.9)
        print()

    print("=" * 66)
    print("КАК ЧИТАТЬ")
    print("=" * 66)
    print()
    print("Шаг 1. Поменяйте местами моторы правого переднего и правого заднего")
    print("        в разъёмах. Перезапустите скрипт.")
    print()
    print("Шаг 2. Сравните с первым прогоном:")
    print()
    print("  Неисправность осталась на том же канале (BCM 24/25):")
    print("    Виновата плата. Обрыв или непроконтаченный вывод G25.")
    print()
    print("  Неисправность ушла на другой канал BCM:")
    print("    Виноват мотор. Осмотрите его, проверьте щётки и обмотку,")
    print("    возьмите запасной.")
    print()
    print("Если канал после перестановки заработал в обе стороны —")
    print("контакт в разъёме отошёл, достаточно переткнуть провод.")
    print("=" * 66)


if __name__ == "__main__":
    main()
