#!/usr/bin/env python3
"""Определение полярности каждого мотора для config.json -> reverse.

Логика: подаём IN1=1, IN2=0 на каждый мотор по очереди.
Мотор, который при этом едет ВПЕРЁД, ставим reverse=false.
Мотор, который едет НАЗАД, ставим reverse=true.

Запуск (робот на полу, колёса должны быть свободны):
    sudo python3 scripts/motor_polarity.py
"""
import ctypes
import sys
import time

MOTORS = [
    ("leftFront",   20, 21, 0),
    ("leftRear",    22, 23, 1),
    ("rightFront",  24, 25, 12),
    ("rightRear",   26, 27, 13),
]

DUTY = 30
DURATION = 1.5

lib = ctypes.CDLL("libpigpio.so")
lib.gpioInitialise.restype = ctypes.c_int
lib.gpioSetMode.argtypes = [ctypes.c_uint, ctypes.c_uint]
lib.gpioWrite.argtypes = [ctypes.c_uint, ctypes.c_uint]
lib.gpioPWM.argtypes = [ctypes.c_uint, ctypes.c_uint]
lib.gpioSetPWMfrequency.argtypes = [ctypes.c_uint, ctypes.c_uint]
lib.gpioSetPWMrange.argtypes = [ctypes.c_uint, ctypes.c_uint]


def main():
    rc = lib.gpioInitialise()
    if rc < 0:
        print(f"gpioInitialise вернул {rc}")
        print("Остановите демон: sudo systemctl stop pigpiod")
        sys.exit(1)

    for _, in1, in2, pwm in MOTORS:
        for pin in (in1, in2, pwm):
            lib.gpioSetMode(pin, 1)
        lib.gpioSetPWMfrequency(pwm, 100)
        lib.gpioSetPWMrange(pwm, 100)

    print("=" * 60)
    print("Каждый мотор сейчас получит IN1=1 IN2=0 на 1.5 секунды.")
    print("Смотрите, в какую сторону крутится КАЖДОЕ колесо.")
    print("=" * 60)
    print()

    for name, in1, in2, pwm in MOTORS:
        print(f"\n>>> {name}  (IN1={in1}, IN2={in2}, PWM={pwm})")
        lib.gpioWrite(in1, 1)
        lib.gpioWrite(in2, 0)
        lib.gpioPWM(pwm, DUTY)
        print(f"    Крутится {DURATION} сек... ", end="", flush=True)
        time.sleep(DURATION)
        lib.gpioPWM(pwm, 0)
        lib.gpioWrite(in1, 0)
        lib.gpioWrite(in2, 0)
        print("стоп")

    print()
    print("=" * 60)
    print("Впишите результат в config.json:")
    print()
    for name, in1, in2, pwm in MOTORS:
        print(f'  "{name}": {{ "in1": {in1}, "in2": {in2}, "pwm": {pwm}, "reverse": ??? }},')
    print()
    print("  reverse=false -> колесо при IN1=1/IN2=0 едет ВПЕРЁД")
    print("  reverse=true  -> колесо при IN1=1/IN2=0 едет НАЗАД")
    print()
    print("Правило: должно быть ровно 2 false и 2 true,")
    print("а передние и задние колёса на одной стороне — одинаковые.")
    print("=" * 60)


if __name__ == "__main__":
    main()
