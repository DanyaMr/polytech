#!/usr/bin/env python3
"""Диагностика правого переднего мотора: живой ли канал IN2 (BCM 25)?

Симптом: rightFront (IN1=BCM 24, IN2=BCM 25, PWM=BCM 12) крутится
только вперёд. Назад не крутится на любой мощности.

Гипотеза: на BCM 25 обрыв. Тогда команда "назад" (IN1=0, IN2=1)
превращается в IN1=0, IN2=0 — это свободный ход, колесо стоит.

Скрипт проверяет все четыре режима H-моста на этом канале.
По результату видно, доходит ли сигнал до BCM 25.

Запуск (робот на полу, колесо свободно):
    sudo python3 scripts/diag_right_front.py
"""
import ctypes
import sys
import time

IN1 = 24
IN2 = 25
PWM = 12
DUTY = 40
DURATION = 1.5

MODES = [
    ("ВПЕРЁД   IN1=1 IN2=0", 1, 0),
    ("НАЗАД    IN1=0 IN2=1", 0, 1),
    ("ТОРМОЗ   IN1=1 IN2=1", 1, 1),
    ("ХОД      IN1=0 IN2=0", 0, 0),
]

lib = ctypes.CDLL("libpigpio.so")
lib.gpioInitialise.restype = ctypes.c_int
lib.gpioSetMode.argtypes = [ctypes.c_uint, ctypes.c_uint]
lib.gpioWrite.argtypes = [ctypes.c_uint, ctypes.c_uint]
lib.gpioPWM.argtypes = [ctypes.c_uint, ctypes.c_uint]
lib.gpioSetPWMfrequency.argtypes = [ctypes.c_uint, ctypes.c_uint]
lib.gpioSetPWMrange.argtypes = [ctypes.c_uint, ctypes.c_uint]


def stop():
    lib.gpioPWM(PWM, 0)
    lib.gpioWrite(IN1, 0)
    lib.gpioWrite(IN2, 0)


def main():
    rc = lib.gpioInitialise()
    if rc < 0:
        print(f"gpioInitialise вернул {rc}")
        print("Остановите демон: sudo systemctl stop pigpiod")
        sys.exit(1)

    for pin in (IN1, IN2, PWM):
        lib.gpioSetMode(pin, 1)
    lib.gpioSetPWMfrequency(PWM, 100)
    lib.gpioSetPWMrange(PWM, 100)

    print("=" * 68)
    print(f"rightFront:  IN1=BCM {IN1}  IN2=BCM {IN2}  PWM=BCM {PWM}  duty={DUTY}")
    print("=" * 68)
    print()
    print("Четыре режима H-моста. Отмечайте, что происходит с колесом.")
    print()

    for label, in1, in2 in MODES:
        print(f"  {label} ... ", end="", flush=True)
        time.sleep(0.4)
        lib.gpioWrite(IN1, in1)
        lib.gpioWrite(IN2, in2)
        if in1 == in2:
            # Тормоз и ход: PWM не участвует, задействуем его для удержания
            lib.gpioPWM(PWM, DUTY)
        else:
            lib.gpioPWM(PWM, DUTY)
        time.sleep(DURATION)
        stop()
        print("стоп")
        time.sleep(0.9)

    print()
    print("=" * 68)
    print("КАК ЧИТАТЬ РЕЗУЛЬТАТЫ")
    print("=" * 68)
    print()
    print("ВПЕРЁД крутится, НАЗАД стоит:")
    print("  Почти наверняка обрыв на BCM 25. Команда 'назад' не доходит,")
    print("  мотор получает IN1=0 IN2=0 и свободно крутится.")
    print()
    print("ВПЕРЁД крутится, НАЗАД тоже, но в ту же сторону:")
    print("  Проводки IN1/IN2 перепутаны. Менять местами в config.json:")
    print("  'in1': 25, 'in2': 24")
    print()
    print("ВПЕРЁД крутится, в ТОРМОЗЕ колесо останавливается мгновенно:")
    print("  Канал живой, надо смотреть дальше.")
    print()
    print("Ничего не крутится вообще:")
    print("  Скрипт запустился до того, как вы вставили провода,")
    print("  либо колесо заклинило. Проверьте, что разъёмы на месте.")
    print("=" * 68)
    print()
    print("Если подтвердился обрыв BCM 25, дальше два пути:")
    print("  1. Найти обрыв в разъёме BCM 25 и переткнуть провод.")
    print("  2. Если разъём недоступен — уточните разводку платы")
    print("     Keyestudio, чтобы перенести IN2 на свободный пин.")
    print("=" * 68)


if __name__ == "__main__":
    main()
