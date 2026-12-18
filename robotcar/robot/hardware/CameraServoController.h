#pragma once

#include "../../common/Interfaces.h"
#include "../Config.h"
#include <thread>
#include <mutex>
#include <condition_variable>
#include <deque>
#include <atomic>

namespace rc {

class CameraServoController : public ICameraServo {
public:
    explicit CameraServoController(const Config& cfg);
    ~CameraServoController() override;

    void pan(int16_t deltaDeg) override;
    void tilt(int16_t deltaDeg) override;
    void center() override;
    int16_t panAngle() const override;
    int16_t tiltAngle() const override;

private:
    void applyAngle(int pin, int angle);
    static int angleToPulseUs(int angle);
    void enqueue(int axis, int target);
    void worker();

    Config cfg_;
    std::atomic<int> pan_;
    std::atomic<int> tilt_;
    bool initialized_{false};

    std::thread worker_;
    std::mutex mtx_;
    std::condition_variable cv_;
    std::deque<std::pair<int, int>> jobs_;
    bool quit_{false};
};

}