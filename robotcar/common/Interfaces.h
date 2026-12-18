#pragma once

#include "Types.h"

namespace rc {

class IMotionController {
public:
    virtual ~IMotionController() = default;
    virtual void move(MoveDirection dir, uint8_t speedPct) = 0;
    virtual void stop() = 0;
    virtual void turn90(bool left, uint16_t msDuration) = 0;
    virtual void setTrim(int pct) { (void)pct; }
    virtual void setTrimBack(int pct) { (void)pct; }
};

class IRangeSensor {
public:
    virtual ~IRangeSensor() = default;
    virtual double distanceCm() = 0;
    virtual bool   isObstacleNear(double thresholdCm) = 0;
};

class ICameraServo {
public:
    virtual ~ICameraServo() = default;
    virtual void pan(int16_t deltaDeg)  = 0;
    virtual void tilt(int16_t deltaDeg) = 0;
    virtual void center() = 0;
    virtual int16_t panAngle()  const = 0;
    virtual int16_t tiltAngle() const = 0;
};

class ILedIndicator {
public:
    virtual ~ILedIndicator() = default;
    virtual void showDirection(MoveDirection d) = 0;
    virtual void showIdle()   = 0;
    virtual void showStop()   = 0;
    virtual void blink()      = 0;
};

}
