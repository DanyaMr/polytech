#!/usr/bin/env python3
"""Диагностика сервоприводов камеры (BCM 6 = pan влево/вправо, BCM 5 = tilt вверх/вниз).

Запуск: sudo python3 scripts/servo_test.py
"""
import ctypes
import sys
import time

PAN = 6   # влево / вправо
TILT = 5  # вверх / вниз

lib = ctypes.CDLL("libpigpio.so")

lib.gpioInitialise.restype = ctypes.c_int
lib.gpioServo.argtypes = [ctypes.c_uint, ctypes.c_uint]
lib.gpioServo.restype = ctypes.c_int
lib.gpioSetMode.argtypes = [ctypes.c_uint, ctypes.c_uint]
lib.gpioGetMode.argtypes = [ctypes.c_uint]
lib.gpioGetMode.restype = ctypes.c_int
lib.gpioGetServoPulsewidth.argtypes = [ctypes.c_uint]
lib.gpioGetServoPulsewidth.restype = ctypes.c_uint


def angle_to_us(angle):
    return int(angle * 11 + 500)


def init():
    rc = lib.gpioInitialise()
    if rc < 0:
        print(f"ОШИБКА: gpioInitialise() вернул {rc}")
        print("Возможно, демон pigpiod уже запущен и держит GPIO.")
        print("Остановите его: sudo systemctl stop pigpiod")
        print("и запустите скрипт без демона.")
        sys.exit(1)
    print(f"pigpio инициализирован (handle={rc})")
    for pin, name in ((PAN, "pan "), (TILT, "tilt")):
        lib.gpioSetMode(pin, 1)  # PI_OUTPUT
        mode = lib.gpioGetMode(pin)
        print(f"  {name} BCM {pin}: mode={mode} (ожидается 1=OUTPUT)")
    print()


def sweep(pin, name):
    print(f"{name} (BCM {pin}): 90 -> 60 -> 120 -> 90")
    for angle in (90, 60, 120, 90):
        us = angle_to_us(angle)
        rc = lib.gpioServo(pin, us)
        readback = lib.gpioGetServoPulsewidth(pin)
        status = "OK" if rc >= 0 else f"ОШИБКА {rc}"
        print(f"  {angle:3d} deg = {us:4d} us  rc={rc} [{status}]  readback={readback} us")
        time.sleep(1.5)
    print()


def main():
    print("=== Тест сервоприводов камеры ===")
    print(f"  pan  (влево/вправо) = BCM {PAN}")
    print(f"  tilt (вверх/вниз)   = BCM {TILT}")
    print()

    init()
    sweep(PAN, "PAN")
    sweep(TILT, "TILT")

    print("Если серво НЕ двигаются, хотя rc=0 и readback совпадает:")
    print("  1. Проверьте питание серво — нужен отдельный 5V, общий GND с Pi.")
    print("     Питание от 3.3V пина Raspberry Pi НЕ работает для серво.")
    print("  2. Проверьте, что сигнальные провода идут на BCM 6 и BCM 5,")
    print("     а не на физические номера 6 и 5 (это разные пины!).")
    print("  3. Проверьте механические ограничения: серво может упираться")
    print("     в упор и не двигаться дальше.")


if __name__ == "__main__":
    main()