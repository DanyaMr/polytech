#include "HcSr04Sensor.h"
#include <pigpio.h>
#include <chrono>
#include <QDebug>

namespace rc {

using clk = std::chrono::steady_clock;

HcSr04Sensor::HcSr04Sensor(const Config& cfg) : cfg_(cfg) {
    lastValidCm_ = cfg_.usMaxCm;
    if (gpioInitialise() < 0) { qWarning() << "pigpio init failed (us)"; return; }
    gpioSetMode(cfg_.usTrig, PI_OUTPUT);
    gpioSetMode(cfg_.usEcho, PI_INPUT);
    gpioWrite(cfg_.usTrig, 0);
    initialized_ = true;
}

HcSr04Sensor::~HcSr04Sensor() = default;

// Один пропущенный эхо-импульс (типично для HC-SR04 при опросе чаще 60 мс)
// не должен выглядеть как «препятствия нет»: держим последнее валидное
// значение несколько циклов, иначе блокировка в Manual снимается сразу же.
double HcSr04Sensor::holdLastValid() {
    if (invalidStreak_ <= kMaxHoldPolls) return lastValidCm_;
    return cfg_.usMaxCm;
}

double HcSr04Sensor::markInvalid() {
    if (invalidStreak_ < 1000000) ++invalidStreak_;
    return holdLastValid();
}

const char* HcSr04Sensor::statusName(Status s) {
    switch (s) {
    case Status::Valid:    return "valid";
    case Status::NoRise:   return "no-rise";
    case Status::NoFall:   return "no-fall";
    case Status::TooNear:  return "too-near";
    case Status::TooFar:   return "too-far";
    case Status::FarHeld:  return "far-held";
    case Status::PreHigh:  return "pre-high";
    case Status::NotReady: return "not-ready";
    }
    return "?";
}

double HcSr04Sensor::distanceCm() {
    lastRawCm_ = -1.0;
    if (!initialized_) {
        lastStatus_ = Status::NotReady;
        return cfg_.usMaxCm;
    }

    // Ждём, пока линия ECHO опустится: если начать замер посреди прошлого
    // импульса, измерение получится мусорным.
    auto pre = clk::now();
    auto preDeadline = pre + std::chrono::microseconds(2000);
    while (gpioRead(cfg_.usEcho) == 1) {
        if (clk::now() > preDeadline) {
            lastStatus_ = Status::PreHigh;
            return markInvalid();
        }
    }

    gpioTrigger(cfg_.usTrig, 10, 1);

    auto t0 = clk::now();
    auto riseDeadline = t0 + std::chrono::microseconds(cfg_.usTimeoutUs);
    while (gpioRead(cfg_.usEcho) == 0) {
        if (clk::now() > riseDeadline) {
            lastStatus_ = Status::NoRise;
            return markInvalid();
        }
    }
    auto rise = clk::now();

    // Отдельный дедлайн для спада: импульс может быть почти на всю
    // максимальную дистанцию (400 см ≈ 23 мс).
    auto fallDeadline = rise + std::chrono::microseconds(cfg_.usTimeoutUs);
    while (gpioRead(cfg_.usEcho) == 1) {
        if (clk::now() > fallDeadline) {
            lastStatus_ = Status::NoFall;
            return markInvalid();
        }
    }
    auto fall = clk::now();

    double us = std::chrono::duration_cast<std::chrono::microseconds>(fall - rise).count();
    double cm = (us * 0.0343) / 2.0;
    lastRawCm_ = cm;
    // <1 см — почти наверняка помеха/дребезг, а не реальная стена.
    if (cm < 1.0) {
        lastStatus_ = Status::TooNear;
        return markInvalid();
    }
    if (cm > cfg_.usMaxCm) {
        lastStatus_ = Status::TooFar;
        return markInvalid();
    }

    // Резкий «прыжок вдаль» принимаем только со второго раза: одиночный
    // выброс не должен снимать блокировку у стены. Прыжок вблизь принимаем
    // сразу — это безопасное направление.
    if (cm > lastValidCm_ + kFarJumpCm) {
        if (++farJumpCount_ < 2) {
            invalidStreak_ = 0;
            lastStatus_ = Status::FarHeld;
            return lastValidCm_;
        }
    }
    farJumpCount_ = 0;

    lastStatus_ = Status::Valid;
    lastValidCm_ = cm;
    invalidStreak_ = 0;
    return cm;
}

bool HcSr04Sensor::isObstacleNear(double thresholdCm) {
    return distanceCm() < thresholdCm;
}

}
