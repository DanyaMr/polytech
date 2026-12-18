#pragma once

#include "../../common/Interfaces.h"
#include "../Config.h"
#include <atomic>

namespace rc {

class PigpioMotorController : public IMotionController {
public:
    explicit PigpioMotorController(const Config& cfg);
    ~PigpioMotorController() override;

    void move(MoveDirection dir, uint8_t speedPct) override;
    void stop() override;
    void turn90(bool left, uint16_t msDuration) override;
    void setTrim(int pct) override;
    void setTrimBack(int pct) override;

    bool isReady() const { return initialized_; }

private:
    struct Motor { MotorPins pins{0,0,0,false,100}; int pwmHandle{-1}; };
    void applyMotor(Motor& m, bool forward, int dutyPercent);
    void applyMotorRaw(Motor& m, bool forward, int dutyRaw);
    void setAll(int duty, bool forward);
    void setTurn(int duty, bool left);
    int  clampDuty(int duty) const;

    Config cfg_;
    Motor leftFront_, leftRear_, rightFront_, rightRear_;
    bool initialized_{false};
    std::atomic<int> trimPct_{0};
    std::atomic<int> trimBackPct_{0};
};

}
