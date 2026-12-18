#!/usr/bin/env python3
"""
Тест каждого колеса по отдельности (вперёд/назад).
Запускать на Raspberry Pi:  sudo python3 wheel_test.py

Пины BCM. Если на вашей плате пины другие — поменяйте в словаре WHEELS ниже.
"""

import time
import sys
import RPi.GPIO as GPIO

# ──────────────────────────────────────────────────────────
#  КОНФИГУРАЦИЯ ПИНОВ (BCM нумерация)
# ──────────────────────────────────────────────────────────
WHEELS = {
    "1. Левое заднее  (leftRear)":   {"in1": 20, "in2": 21, "pwm": 0,
                                      "fwd": (0, 1)},   # IN1=LOW,  IN2=HIGH → вперёд
    "2. Левое переднее(leftFront)":  {"in1": 22, "in2": 23, "pwm": 1,
                                      "fwd": (1, 0)},   # IN1=HIGH, IN2=LOW  → вперёд
    "3. Правое заднее (rightRear)":  {"in1": 24, "in2": 25, "pwm": 12,
                                      "fwd": (1, 0)},   # IN1=HIGH, IN2=LOW  → вперёд
    "4. Правое передн.(rightFront)": {"in1": 26, "in2": 27, "pwm": 13,
                                      "fwd": (0, 1)},   # IN1=LOW,  IN2=HIGH → вперёд
}

PWM_FREQ = 100      # Гц (как в коде разработчиков)
DEFAULT_DUTY = 50   # скорость для теста (50% — не太快, чтобы увидеть направление)
DEFAULT_DURATION = 2.0  # секунд крутится в каждую сторону


# ──────────────────────────────────────────────────────────
#  ИНИЦИАЛИЗАЦИЯ
# ──────────────────────────────────────────────────────────
def setup():
    GPIO.setmode(GPIO.BCM)
    GPIO.setwarnings(False)
    for w in WHEELS.values():
        GPIO.setup(w["in1"], GPIO.OUT)
        GPIO.setup(w["in2"], GPIO.OUT)
        GPIO.setup(w["pwm"], GPIO.OUT)
        GPIO.output(w["in1"], GPIO.LOW)
        GPIO.output(w["in2"], GPIO.LOW)
        w["_pwm"] = GPIO.PWM(w["pwm"], PWM_FREQ)
        w["_pwm"].start(0)
    print("GPIO инициализирован. Все пины выставлены в LOW.\n")


def cleanup():
    for w in WHEELS.values():
        w["_pwm"].ChangeDutyCycle(0)
        w["_pwm"].stop()
    GPIO.cleanup()
    print("\nGPIO очищен.")


# ──────────────────────────────────────────────────────────
#  УПРАВЛЕНИЕ ОДНИМ КОЛЕСОМ
# ──────────────────────────────────────────────────────────
def spin_wheel(name, direction, duty, duration):
    """direction: 'forward' или 'backward'"""
    w = WHEELS[name]
    fwd = w["fwd"]  # (in1_val, in2_val) для движения ВПЕРЁД

    if direction == "forward":
        in1, in2 = fwd
    else:
        in1, in2 = fwd[1], fwd[0]   # реверс — поменять местами

    GPIO.output(w["in1"], in1)
    GPIO.output(w["in2"], in2)
    w["_pwm"].ChangeDutyCycle(duty)

    label = "ВПЕРЁД" if direction == "forward" else "НАЗАД"
    print(f"  → {label}  duty={duty}%  {duration:.1f}c  "
          f"(IN1={in1} IN2={in2} PWM={w['pwm']})")

    time.sleep(duration)

    w["_pwm"].ChangeDutyCycle(0)
    GPIO.output(w["in1"], GPIO.LOW)
    GPIO.output(w["in2"], GPIO.LOW)
    time.sleep(0.3)


def test_wheel(name, duty, duration):
    """Тест одного колеса: вперёд, пауза, назад"""
    print(f"\n{'='*50}")
    print(f"  ТЕСТ КОЛЕСА: {name}")
    print(f"  Пины: IN1={WHEELS[name]['in1']}  IN2={WHEELS[name]['in2']}  "
          f"PWM={WHEELS[name]['pwm']}")
    print(f"{'='*50}")
    print("  Вперёд:")
    spin_wheel(name, "forward", duty, duration)
    print("  Назад:")
    spin_wheel(name, "backward", duty, duration)
    print(f"  Готово. Колесо должно было крутиться 2 раза "
          f"(вперёд {duration:.1f}c, назад {duration:.1f}c).")


def test_all(duty, duration):
    """Тест всех колёс по очереди"""
    for name in WHEELS:
        test_wheel(name, duty, duration)
        time.sleep(1.0)
    print("\n" + "=" * 50)
    print("  ВСЕ КОЛЁСА ПРОТЕСТИРОВАНЫ")
    print("=" * 50)


# ──────────────────────────────────────────────────────────
#  МЕНЮ
# ──────────────────────────────────────────────────────────
def menu():
    print("=" * 50)
    print("  ТЕСТ КОЛЁС РОБОТА")
    print("=" * 50)
    print(f"  Частота PWM: {PWM_FREQ} Гц")
    print(f"  Duty по умолчанию: {DEFAULT_DUTY}%")
    print(f"  Длительность: {DEFAULT_DURATION} сек на направление")
    print()
    print("  0 — Тест ВСЕХ колёс по очереди")
    for i, name in enumerate(WHEELS, 1):
        print(f"  {i} — {name}")
    print("  Q — Выход")
    print()


def main():
    setup()
    try:
        while True:
            menu()
            choice = input("Выбор > ").strip().lower()

            if choice == "q":
                break
            elif choice == "0":
                test_all(DEFAULT_DUTY, DEFAULT_DURATION)
            elif choice in ("1", "2", "3", "4"):
                names = list(WHEELS.keys())
                name = names[int(choice) - 1]
                test_wheel(name, DEFAULT_DUTY, DEFAULT_DURATION)
            else:
                print("Неверный выбор. Введите 0-4 или Q.")

            print()
            input("Нажмите Enter для продолжения...")
            print()

    except KeyboardInterrupt:
        print("\nПрервано пользователем.")
    finally:
        cleanup()


if __name__ == "__main__":
    main()
