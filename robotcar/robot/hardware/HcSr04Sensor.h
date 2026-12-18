#pragma once

#include "../../common/Interfaces.h"
#include "../Config.h"

namespace rc {

class HcSr04Sensor : public IRangeSensor {
public:
    explicit HcSr04Sensor(const Config& cfg);
    ~HcSr04Sensor() override;

    enum class Status {
        Valid,        // свежий корректный эхо-импульс
        NoRise,       // эхо не началось (нет отражения)
        NoFall,       // эхо не закончилось (тайм-аут)
        TooNear,      // < 1 см — помеха
        TooFar,       // больше maxValidCm
        FarHeld,      // резкий скачок вдаль, удержано прошлое значение
        PreHigh,      // ECHO не опустился перед замером
        NotReady      // pigpio не инициализирован
    };

    double distanceCm() override;
    bool isObstacleNear(double thresholdCm) override;
    bool isReady() const { return initialized_; }

    Status lastStatus() const { return lastStatus_; }
    double lastRawCm() const { return lastRawCm_; }
    int    invalidStreak() const { return invalidStreak_; }
    int    farJumpCount() const { return farJumpCount_; }
    static const char* statusName(Status s);

private:
    double holdLastValid();
    double markInvalid();

    Config cfg_;
    bool initialized_{false};
    double lastValidCm_{0.0};
    int invalidStreak_{0};
    int farJumpCount_{0};
    Status lastStatus_{Status::Valid};
    double lastRawCm_{-1.0};
    static constexpr int kMaxHoldPolls = 10;
    static constexpr double kFarJumpCm = 40.0;
};

}
