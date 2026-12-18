#include "CameraServoController.h"
#include <pigpio.h>
#include <thread>
#include <chrono>
#include <QDebug>

namespace rc {

CameraServoController::CameraServoController(const Config& cfg)
    : cfg_(cfg), pan_(cfg.panInit), tilt_(cfg.tiltInit)
{
    int init = gpioInitialise();
    if (init < 0) { qWarning() << "pigpio init failed (servo), err=" << init; return; }

    gpioSetMode(cfg_.camPanPin,  PI_OUTPUT);
    gpioSetMode(cfg_.camTiltPin, PI_OUTPUT);
    applyAngle(cfg_.camPanPin,  pan_.load());
    applyAngle(cfg_.camTiltPin, tilt_.load());
    initialized_ = true;

    worker_ = std::thread(&CameraServoController::worker, this);

    qInfo() << "CameraServoController: pan BCM" << cfg_.camPanPin
            << "tilt BCM" << cfg_.camTiltPin
            << "stepDelay=" << cfg_.camStepDelayMs << "ms";
}

CameraServoController::~CameraServoController() {
    {
        std::lock_guard<std::mutex> lk(mtx_);
        quit_ = true;
    }
    cv_.notify_all();
    if (worker_.joinable()) worker_.join();
    if (initialized_) {
        gpioServo(cfg_.camPanPin,  0);
        gpioServo(cfg_.camTiltPin, 0);
    }
}

int CameraServoController::angleToPulseUs(int angle) {
    if (angle < 0)   angle = 0;
    if (angle > 180) angle = 180;
    return angle * 11 + 500;
}

void CameraServoController::applyAngle(int pin, int angle) {
    gpioServo(pin, angleToPulseUs(angle));
}

int16_t CameraServoController::panAngle() const  { return static_cast<int16_t>(pan_.load()); }
int16_t CameraServoController::tiltAngle() const { return static_cast<int16_t>(tilt_.load()); }

void CameraServoController::enqueue(int axis, int target) {
    if (axis == 0) { if (target < cfg_.panMin)  target = cfg_.panMin;
                     if (target > cfg_.panMax)  target = cfg_.panMax; }
    else           { if (target < cfg_.tiltMin) target = cfg_.tiltMin;
                     if (target > cfg_.tiltMax) target = cfg_.tiltMax; }
    {
        std::lock_guard<std::mutex> lk(mtx_);
        bool replaced = false;
        for (auto& j : jobs_) {
            if (j.first == axis) { j.second = target; replaced = true; break; }
        }
        if (!replaced) jobs_.emplace_back(axis, target);
    }
    cv_.notify_one();
}

void CameraServoController::pan(int16_t deltaDeg) {
    enqueue(0, pan_.load() + deltaDeg);
}

void CameraServoController::tilt(int16_t deltaDeg) {
    enqueue(1, tilt_.load() + deltaDeg);
}

void CameraServoController::center() {
    enqueue(0, cfg_.panInit);
    enqueue(1, cfg_.tiltInit);
}

void CameraServoController::worker() {
    const auto delay = std::chrono::milliseconds(cfg_.camStepDelayMs > 0 ? cfg_.camStepDelayMs : 60);

    while (true) {
        std::pair<int, int> job;
        {
            std::unique_lock<std::mutex> lk(mtx_);
            cv_.wait(lk, [this]{ return quit_ || !jobs_.empty(); });
            if (quit_ && jobs_.empty()) return;
            job = jobs_.front();
            jobs_.pop_front();
        }

        const bool isPan = (job.first == 0);
        const int pin  = isPan ? cfg_.camPanPin : cfg_.camTiltPin;
        std::atomic<int>& cur = isPan ? pan_ : tilt_;

        int target = job.second;
        while (cur.load() != target) {
            if (quit_) return;
            int step = cur.load() + (target > cur.load() ? 1 : -1);
            cur.store(step);
            applyAngle(pin, step);
            std::this_thread::sleep_for(delay);

            std::lock_guard<std::mutex> lk(mtx_);
            if (!jobs_.empty() && jobs_.front().first == job.first) {
                target = jobs_.front().second;
                jobs_.pop_front();
            }
        }
    }
}

}