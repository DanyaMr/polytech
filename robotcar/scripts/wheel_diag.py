#!/usr/bin/env python3
"""Проверка каждого мотора по отдельности.

Запуск: sudo python3 scripts/wheel_diag.py
"""
import ctypes
import sys
import time

M = {
    "leftFront":   (20, 21, 0),
    "leftRear":    (22, 23, 1),
    "rightFront":  (24, 25, 12),
    "rightRear":   (26, 27, 13),
}

FREQ = 100
DUTY = 27

lib = ctypes.CDLL("libpigpio.so")
lib.gpioInitialise.restype = ctypes.c_int
lib.gpioSetMode.argtypes = [ctypes.c_uint, ctypes.c_uint]
lib.gpioWrite.argtypes = [ctypes.c_uint, ctypes.c_uint]
lib.gpioWrite.restype = ctypes.c_int
lib.gpioSetPWMfrequency.argtypes = [ctypes.c_uint, ctypes.c_uint]
lib.gpioSetPWMfrequency.restype = ctypes.c_int
lib.gpioSetPWMrange.argtypes = [ctypes.c_uint, ctypes.c_uint]
lib.gpioSetPWMrange.restype = ctypes.c_int
lib.gpioGetPWMrange.argtypes = [ctypes.c_uint]
lib.gpioGetPWMrange.restype = ctypes.c_int
lib.gpioPWM.argtypes = [ctypes.c_uint, ctypes.c_uint]
lib.gpioPWM.restype = ctypes.c_int


def main():
    rc = lib.gpioInitialise()
    if rc < 0:
        print(f"gpioInitialise вернул {rc}")
        print("Остановите демон: sudo systemctl stop pigpiod")
        sys.exit(1)
    print(f"pigpio инициализирован (handle={rc})\n")

    for name, (in1, in2, pwm) in M.items():
        for pin in (in1, in2, pwm):
            lib.gpioSetMode(pin, 1)
        f = lib.gpioSetPWMfrequency(pwm, FREQ)
        r = lib.gpioSetPWMrange(pwm, 100)
        ur = lib.gpioGetPWMrange(pwm)
        print(f"{name:12s} IN1={in1:2d} IN2={in2:2d} PWM={pwm:2d}  "
              f"freq={f} range={r} usable={ur}")

    print("\n--- Тест: каждое колесо ВПЕРЁД на 1.5 сек ---")
    for name, (in1, in2, pwm) in M.items():
        print(f"\n>>> {name} (PWM {pwm})")
        lib.gpioWrite(in1, 1)
        lib.gpioWrite(in2, 0)
        rcw = lib.gpioPWM(pwm, DUTY)
        print(f"    gpioPWM({pwm}, {DUTY}) = {rcw}  (должно быть >= 0)")
        time.sleep(1.5)
        lib.gpioPWM(pwm, 0)
        lib.gpioWrite(in1, 0)
        lib.gpioWrite(in2, 0)
        print(f"    Остановитесь и посмотрите: крутилось ли колесо {name}?")
        time.sleep(0.8)

    print("\nЕсли колесо НЕ крутится, а rc >= 0:")
    print("  - проблема в проводах к этому мотору (IN1/IN2/PWM)")
    print("  - или этот PWM-пин занят чем-то ещё")
    print()
    print("Проверка: GPIO 12 часто занят. Попробуйте перенести rightFront")
    print("на свободный пин, например PWM=16 в config/config.json")


if __name__ == "__main__":
    main()
