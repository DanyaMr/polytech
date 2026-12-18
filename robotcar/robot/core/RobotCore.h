#pragma once

#include "../../common/Interfaces.h"
#include "../../common/Types.h"
#include "../../common/Protocol.h"
#include "../Config.h"
#include "Logger.h"
#include <QObject>
#include <QTimer>
#include <QElapsedTimer>
#include <cstddef>
#include <memory>
#include <atomic>
#include <functional>
#include <vector>

namespace rc {

class CommServer;
class CameraService;
class HcSr04Sensor;

class RobotCore : public QObject {
    Q_OBJECT
public:
    RobotCore(const Config& cfg, QObject* parent = nullptr);
    ~RobotCore();

    void start();
    void handleCommand(const proto::Command& cmd);
    Logger& logger() { return logger_; }
    CameraService* camera() { return camera_.get(); }

    RobotMode mode() const { return mode_.load(); }
    double lastDistanceCm() const { return lastDistCm_.load(); }
    int16_t cameraPan() const;
    int16_t cameraTilt() const;
    bool obstacleNear() const { return obstacleNear_.load(); }

signals:
    void obstacleDetected(double distCm);
    void telemetryReady();

private:
    void setupHardware();
    void setupComm();
    void setupCamera();
    void setMode(RobotMode m);
    void doManualMove(MoveDirection dir, uint8_t speed);
    void holdDirection(MoveDirection dir);
    bool manualMoveBlocked();
    void doCameraMove(CameraAxis axis, int16_t delta);
    void turnStep(bool left);
    void turnAsync(bool left, std::function<void()> done);
    void startThereAndBack();
    void tabForwardDone(const char* why);
    void tabBackDone();
    void startBatch(const std::vector<proto::BatchStep>& steps);
    void runBatchStep();
    void batchForwardDone(const char* why);
    void nextBatchStep();
    void finishBatch();
    void emergencyStop();
    void pollSensors();
    void checkAutonomousObstacle(const char* tag, bool hardClose);
    void abortMotionForObstacle(const char* tag);
    void updateTelemetry();
    void onLinkLost();
    void startRecording(const QString& reason);

    Config cfg_;
    Logger logger_;
    std::unique_ptr<IMotionController> motor_;
    std::unique_ptr<IRangeSensor>      us_;
    HcSr04Sensor*                      usHc_{nullptr};
    std::unique_ptr<ICameraServo>      camServo_;
    std::unique_ptr<ILedIndicator>     led_;
    std::unique_ptr<CommServer>        comm_;
    std::unique_ptr<CameraService>     camera_;

    enum class TabPhase { Idle, Forward, Turning, Back };
    enum class BatchPhase { Idle, Moving, Turning };

    QTimer sensorTimer_;
    QTimer telemTimer_;
    QTimer holdTimer_;

    std::atomic<RobotMode> mode_{RobotMode::Idle};
    std::atomic<double> lastDistCm_{400.0};
    std::atomic_bool obstacleNear_{false};
    std::atomic_bool linkAlive_{false};
    std::atomic<MoveDirection> holdDir_{MoveDirection::Stop};
    std::atomic<uint8_t> holdDuty_{0};
    MoveDirection lastAppliedDir_{MoveDirection::Stop};
    uint8_t       lastAppliedDuty_{0};
    std::atomic<int> turnLeftMs_{450};
    std::atomic<int> turnRightMs_{450};
    std::atomic<int> trimPct_{0};
    std::atomic<int> trimBackPct_{0};
    std::atomic<bool> manualUnlock_{false};
    std::atomic<bool> manualBlocked_{false};
    std::atomic<bool> blockNoticeShown_{false};
    double lastUsLogCm_{-1.0};
    int    lastUsLogStatus_{-1};
    QElapsedTimer usLogTimer_;
    std::atomic<int>  manualClearCount_{0};
    std::atomic<bool> linkLossActive_{false};
    // Автономные манёвры: не путаем стену, к которой специально подъехали,
    // с новым препятствием. Флаг взводится после того, как датчик станет чистым.
    std::atomic<bool> obstacleGuardArmed_{false};
    std::atomic<int>  obstacleAbortCount_{0};
    std::atomic<bool> batchObstacleAbort_{false};

    std::atomic<TabPhase> tabPhase_{TabPhase::Idle};
    std::chrono::steady_clock::time_point tabStart_;
    int tabForwardMs_{0};

    std::atomic<BatchPhase> batchPhase_{BatchPhase::Idle};
    std::atomic_bool batchRunning_{false};
    std::atomic<uint32_t> batchGen_{0};   // защита от таймеров/колбэков старого сценария
    std::vector<proto::BatchStep> batchSteps_;
    std::size_t batchIdx_{0};
    std::chrono::steady_clock::time_point batchStepStart_;
};

}
