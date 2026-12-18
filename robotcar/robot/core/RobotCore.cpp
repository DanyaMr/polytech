#include "RobotCore.h"
#include "../comm/CommServer.h"
#include "../camera/CameraService.h"
#include "../hardware/PigpioMotorController.h"
#include "../hardware/HcSr04Sensor.h"
#include "../hardware/CameraServoController.h"
#include "../hardware/LedMatrixController.h"
#include <QJsonObject>
#include <QJsonArray>
#include <QJsonDocument>
#include <chrono>
#include <cmath>
#include <QDebug>

namespace rc {

using clk = std::chrono::steady_clock;

RobotCore::RobotCore(const Config& cfg, QObject* parent)
    : QObject(parent), cfg_(cfg), logger_(cfg_.logRingSize, QString::fromStdString(cfg_.logFilePath)) {
    turnLeftMs_  = cfg_.turn90LeftMs;
    turnRightMs_ = cfg_.turn90RightMs;
    trimPct_     = cfg_.motorTrimPct;
    trimBackPct_ = cfg_.motorTrimBackPct;
    setupHardware();
    motor_->setTrim(cfg_.motorTrimPct);
    motor_->setTrimBack(cfg_.motorTrimBackPct);
    setupComm();
    setupCamera();
}

RobotCore::~RobotCore() { emergencyStop(); }

void RobotCore::setupHardware() {
    motor_     = std::make_unique<PigpioMotorController>(cfg_);
    auto us = std::make_unique<HcSr04Sensor>(cfg_);
    usHc_      = us.get();
    us_        = std::move(us);
    camServo_  = std::make_unique<CameraServoController>(cfg_);
    led_       = std::make_unique<LedMatrixController>(cfg_.ledSclk, cfg_.ledDio,
                                                       cfg_.ledRotate90, cfg_.ledMirrorH,
                                                       cfg_.ledMirrorV, cfg_.ledOffsetCols);

    const auto* motor = dynamic_cast<const PigpioMotorController*>(motor_.get());
    const auto* sensor = dynamic_cast<const HcSr04Sensor*>(us_.get());
    if (!motor || !motor->isReady() || !sensor || !sensor->isReady()) {
        logger_.error("hw", "pigpio init FAILED (motor/ultrasonic not ready) — "
                            "моторы и датчик работать не будут");
    } else {
        logger_.info("hw", "Hardware initialized (pigpio OK)");
    }
}

void RobotCore::setupComm() {
    comm_ = std::make_unique<CommServer>(cfg_, &logger_, this);
    comm_->setCommandHandler([this](const proto::Command& c){ handleCommand(c); });

    connect(comm_.get(), &CommServer::linkLost, this, [this]{
        linkAlive_ = false;
        onLinkLost();
    });
    connect(comm_.get(), &CommServer::clientConnected, this, [this](const QString& a){
        linkLossActive_ = false;
        linkAlive_ = true;
        logger_.info("core", "Link established with " + a);
        comm_->sendLogDump(logger_.dumpAll());
        if (camera_) {
            QString clientIp = a;
            clientIp.remove("::ffff:");
            camera_->setClientEndpoint(clientIp, cfg_.videoPort);
            camera_->start();
            if (camera_->isRecording()) {
                camera_->setRecording(false);
                logger_.info("cam", "Recording stopped (link restored)");
            }
            logger_.info("cam", QString("Video streaming to %1:%2").arg(clientIp).arg(cfg_.videoPort));
        }
    });
    connect(comm_.get(), &CommServer::clientDisconnected, this, [this]{
        linkAlive_ = false;
        logger_.warn("core", "Client disconnected");
        onLinkLost();
    });

    connect(comm_.get(), &CommServer::linkRestored, this, [this]{
        linkAlive_ = true;
        linkLossActive_ = false;
        if (camera_ && camera_->isRecording()) {
            camera_->setRecording(false);
            logger_.info("cam", "Recording stopped (link restored)");
        }
    });
    connect(&logger_, &Logger::logEventJson, this, [this](const QString& json){
        if (linkAlive_ && cfg_.logStreamToMac) {
            comm_->broadcastEvent("log", QJsonDocument::fromJson(json.toLatin1()).object());
        }
    });
}

void RobotCore::setupCamera() {
    camera_ = std::make_unique<CameraService>(cfg_, this);
    connect(camera_.get(), &CameraService::qualityChanged, this, [this](int tier, int q, int w, int h){
        logger_.info("cam", QString("Quality tier=%1 q=%2 %3x%4").arg(tier).arg(q).arg(w).arg(h));
    });
    connect(camera_.get(), &CameraService::error, this, [this](const QString& m){
        logger_.error("cam", m);
    });
}

void RobotCore::start() {
    comm_->start();

    // HC-SR04 требует не чаще одного замера примерно раз в 60 мс.
    // При 25 мс ECHO не успевает опуститься: в логах идут pre-high/no-fall,
    // датчик «залипает» и перестаёт видеть что-либо.
    int usInterval = cfg_.usPollMs < 60 ? 60 : cfg_.usPollMs;
    if (usInterval != cfg_.usPollMs) {
        logger_.warn("us", QString("pollMs=%1 too fast for HC-SR04, using %2 ms")
                         .arg(cfg_.usPollMs).arg(usInterval));
    }
    // Одиночный таймер: следующий замер планируется только после возврата
    // из distanceCm(). Иначе таймаут 30 мс «съедает» интервал, и следующий
    // импульс уходит почти сразу — датчик снова залипает.
    sensorTimer_.setSingleShot(true);
    sensorTimer_.setInterval(usInterval);
    connect(&sensorTimer_, &QTimer::timeout, this, &RobotCore::pollSensors);
    sensorTimer_.start();

    holdTimer_.setInterval(120);
    connect(&holdTimer_, &QTimer::timeout, this, [this]{
        holdDirection(holdDir_.load());
    });
    holdTimer_.start();

    telemTimer_.setInterval(200);
    connect(&telemTimer_, &QTimer::timeout, this, &RobotCore::updateTelemetry);
    telemTimer_.start();

    logger_.info("core", "RobotCore started, mode=Idle");
}

void RobotCore::setMode(RobotMode m) {
    if (mode_ == RobotMode::Emergency && m != RobotMode::Idle) {
        logger_.warn("core", "Cannot leave Emergency except via Idle");
        return;
    }
    RobotMode prev = mode_.load();
    mode_ = m;
    obstacleGuardArmed_ = false;
    obstacleAbortCount_ = 0;
    logger_.info("core", QString("Mode -> %1").arg(modeToString(m)));
    if (prev == RobotMode::ThereAndBack && m != RobotMode::ThereAndBack) {
        tabPhase_ = TabPhase::Idle;
        motor_->stop();
        lastAppliedDir_ = MoveDirection::Stop;
        lastAppliedDuty_ = 0;
        holdDir_ = MoveDirection::Stop;
        holdDuty_ = 0;
    }
    if (prev == RobotMode::Batch && m != RobotMode::Batch) {
        ++batchGen_;
        batchPhase_ = BatchPhase::Idle;
        if (batchRunning_.exchange(false)) {
            batchSteps_.clear();
            batchIdx_ = 0;
            motor_->stop();
            lastAppliedDir_ = MoveDirection::Stop;
            lastAppliedDuty_ = 0;
            holdDir_ = MoveDirection::Stop;
            holdDuty_ = 0;
            const bool obstacleAbort = batchObstacleAbort_.exchange(false);
            const char* reason = (m == RobotMode::Emergency) ? "estop"
                               : (m == RobotMode::Manual)    ? "manual"
                               : obstacleAbort               ? "obstacle"
                                                              : "aborted";
            logger_.warn("batch", QString("Batch aborted (%1)").arg(reason));
            comm_->broadcastEvent(proto::EVT_BATCH_DONE, {{"ok", false}, {"reason", reason}});
        }
    }
    if (m == RobotMode::Idle) {
        motor_->stop();
        lastAppliedDir_ = MoveDirection::Stop;
        lastAppliedDuty_ = 0;
        holdDir_ = MoveDirection::Stop;
        holdDuty_ = 0;
        led_->showIdle();
    }
}

void RobotCore::handleCommand(const proto::Command& cmd) {
    std::visit([&](auto&& v){
        using T = std::decay_t<decltype(v)>;
        if constexpr (std::is_same_v<T, proto::CmdMove>) {
            if (v.dir != MoveDirection::Stop && mode_ != RobotMode::Manual) {
                if (mode_ != RobotMode::Idle) return;
                setMode(RobotMode::Manual);
            }
            if (mode_ == RobotMode::Manual) doManualMove(v.dir, v.speed);
        } else if constexpr (std::is_same_v<T, proto::CmdCamera>) {
            doCameraMove(v.axis, v.deltaDeg);
        } else if constexpr (std::is_same_v<T, proto::CmdSetMode>) {
            if (v.mode == RobotMode::ThereAndBack) startThereAndBack();
            else setMode(v.mode);
        } else if constexpr (std::is_same_v<T, proto::CmdEmergency>) {
            emergencyStop();
        } else if constexpr (std::is_same_v<T, proto::CmdSetTurnTime>) {
            int l = v.leftMs  < 50 ? 50 : v.leftMs;
            int r = v.rightMs < 50 ? 50 : v.rightMs;
            turnLeftMs_  = l;
            turnRightMs_ = r;
            cfg_.turn90LeftMs  = l;
            cfg_.turn90RightMs = r;
            logger_.info("core", QString("Turn time set: left=%1 ms, right=%2 ms").arg(l).arg(r));
        } else if constexpr (std::is_same_v<T, proto::CmdSetTrim>) {
            int p  = v.pct  < -50 ? -50 : v.pct  > 50 ? 50 : v.pct;
            int pb = v.back < -50 ? -50 : v.back > 50 ? 50 : v.back;
            trimPct_ = p;
            trimBackPct_ = pb;
            cfg_.motorTrimPct = p;
            cfg_.motorTrimBackPct = pb;
            motor_->setTrim(p);
            motor_->setTrimBack(pb);
            logger_.info("core", QString("Trim set: fwd %1% (left %2, right %3), back %4% (left %5, right %6)")
                         .arg(p).arg(100 + p).arg(100 - p)
                         .arg(pb).arg(100 + pb).arg(100 - pb));
        } else if constexpr (std::is_same_v<T, proto::CmdTurn90>) {
            if (mode_ != RobotMode::Manual) {
                logger_.warn("core", "Turn test blocked: not in Manual mode");
                return;
            }
            holdDir_ = MoveDirection::Stop;
            holdDuty_ = 0;
            motor_->stop();
            logger_.info("core", QString("Turn test: %1").arg(v.left ? "left" : "right"));
            turnStep(v.left);
            motor_->stop();
        } else if constexpr (std::is_same_v<T, proto::CmdSetManualUnlock>) {
            bool was = manualUnlock_.exchange(v.on);
            if (was != v.on) {
                blockNoticeShown_ = false;
                logger_.warn("core", v.on
                    ? "Manual drive UNLOCKED: obstacle check disabled"
                    : "Manual drive locked: obstacle check enabled");
            }
            if (!v.on && manualBlocked_.load() && lastAppliedDir_ != MoveDirection::Stop) {
                holdDir_ = MoveDirection::Stop;
                holdDuty_ = 0;
                lastAppliedDir_ = MoveDirection::Stop;
                lastAppliedDuty_ = 0;
                motor_->stop();
                led_->showStop();
            }
        } else if constexpr (std::is_same_v<T, proto::CmdSetCameraBounds>) {
            Q_UNUSED(v);
            logger_.info("core", "Camera bounds update (TODO)");
        } else if constexpr (std::is_same_v<T, proto::CmdThereAndBack>) {
            startThereAndBack();
        } else if constexpr (std::is_same_v<T, proto::CmdBatchRun>) {
            startBatch(v.steps);
        } else if constexpr (std::is_same_v<T, proto::CmdRecList>) {
            QJsonArray files;
            if (camera_) {
                for (const auto& info : camera_->listRecordings()) {
                    QJsonObject fo;
                    fo["name"] = info.name;
                    fo["size"] = info.size;
                    files.append(fo);
                }
            }
            QJsonObject extra;
            extra["files"] = files;
            extra["recording"] = camera_ ? camera_->isRecording() : false;
            comm_->broadcastEvent(proto::EVT_REC_LIST, extra);
            logger_.info("cam", QString("Recording list sent: %1 file(s)").arg(files.size()));
        } else if constexpr (std::is_same_v<T, proto::CmdRecFetch>) {
            QString name = QString::fromStdString(v.name);
            qint64 total = -1;
            QByteArray data;
            if (camera_) data = camera_->readRecordingChunk(name, v.offset, v.len, &total);
            if (total < 0) {
                QJsonObject extra;
                extra["name"] = name;
                extra["msg"]  = "file not found";
                comm_->broadcastEvent(proto::EVT_REC_ERROR, extra);
                logger_.warn("cam", "Recording fetch failed: " + name);
            } else {
                QJsonObject extra;
                extra["name"]  = name;
                extra["off"]   = static_cast<qint64>(v.offset);   // int64_t≠qint64 на aarch64
                extra["total"] = total;
                extra["eof"]   = (v.offset + data.size() >= total);
                extra["data"]  = QString::fromLatin1(data.toBase64());
                comm_->broadcastEvent(proto::EVT_REC_CHUNK, extra);
            }
        } else if constexpr (std::is_same_v<T, proto::CmdRecDelete>) {
            const QString name = QString::fromStdString(v.name);
            int deleted = 0;
            if (camera_) {
                deleted = v.all ? camera_->deleteAllRecordings() : camera_->deleteRecording(name);
            }
            QJsonObject extra;
            extra["name"]    = name;
            extra["all"]    = v.all;
            extra["deleted"] = deleted;
            extra["msg"]    = deleted > 0
                ? QString("удалено файлов: %1").arg(deleted)
                : QString("нечего удалять");
            comm_->broadcastEvent(proto::EVT_REC_DELETED, extra);
            logger_.info("cam", QString("Recording delete (%1): %2 file(s)")
                             .arg(v.all ? QString("все") : name).arg(deleted));
        } else if constexpr (std::is_same_v<T, proto::CmdNetMetrics>) {
            if (camera_) camera_->reportNetworkMetrics(v.rttMs, v.lossPct);
            logger_.debug("net", QString("Metrics rtt=%1ms loss=%2%").arg(v.rttMs).arg(v.lossPct));
        } else if constexpr (std::is_same_v<T, proto::CmdLed>) {
            if (auto* led = dynamic_cast<LedMatrixController*>(led_.get())) {
                if (v.pattern == 0)      led->showBlank();
                else if (v.pattern == 99) led->showAllOn();
                else                      led->showPattern(v.pattern);
                logger_.info("led", QString("Manual pattern %1").arg(v.pattern));
            } else {
                logger_.warn("led", "LED controller is not TM1637, ignored");
            }
        }
    }, cmd);
}

void RobotCore::doManualMove(MoveDirection dir, uint8_t speed) {
    logger_.info("core", QString("doManualMove dir=%1 speed=%2 mode=%3 obstacle=%4 dist=%5")
                 .arg(static_cast<int>(dir)).arg(speed)
                 .arg(modeToString(mode_.load()))
                 .arg(obstacleNear_.load() ? "Y" : "N")
                 .arg(lastDistCm_.load(), 0, 'f', 1));
    if (mode_ != RobotMode::Manual) {
        logger_.warn("core", "Move blocked: not in Manual mode");
        return;
    }
    if (dir == MoveDirection::Stop) {
        holdDir_ = MoveDirection::Stop;
        holdDuty_ = 0;
        lastAppliedDir_ = MoveDirection::Stop;
        lastAppliedDuty_ = 0;
        motor_->stop();
        led_->showStop();
        return;
    }

    if (manualMoveBlocked()) {
        holdDir_ = MoveDirection::Stop;
        holdDuty_ = 0;
        if (lastAppliedDir_ != MoveDirection::Stop) {
            lastAppliedDir_ = MoveDirection::Stop;
            lastAppliedDuty_ = 0;
            motor_->stop();
            led_->showStop();
        }
        if (!blockNoticeShown_.exchange(true)) {
            logger_.warn("core", QString("Move blocked: obstacle at %1 cm — press Unlock to drive")
                         .arg(lastDistCm_.load(), 0, 'f', 1));
        }
        return;
    }

    holdDir_ = dir;
    holdDuty_ = speed == 0 ? static_cast<uint8_t>(cfg_.defaultDuty) : speed;

    motor_->move(dir, speed);
    lastAppliedDir_ = dir;
    lastAppliedDuty_ = speed;
    led_->showDirection(dir);
}

bool RobotCore::manualMoveBlocked() {
    return manualBlocked_.load() && !manualUnlock_.load();
}

void RobotCore::holdDirection(MoveDirection dir) {
    MoveDirection current = holdDir_.load();
    if (current == MoveDirection::Stop) return;
    if (dir != current) return;
    if (mode_ != RobotMode::Manual) return;
    if (manualMoveBlocked()) return;
    uint8_t duty = holdDuty_.load();
    if (duty == 0) duty = cfg_.defaultDuty;
    if (current == lastAppliedDir_ && duty == lastAppliedDuty_) return;
    motor_->move(dir, duty);
    lastAppliedDir_ = current;
    lastAppliedDuty_ = duty;
}

void RobotCore::doCameraMove(CameraAxis axis, int16_t delta) {
    if (delta == -999) { camServo_->center(); return; }
    if (axis == CameraAxis::Pan)  camServo_->pan(delta);
    else                          camServo_->tilt(delta);
    logger_.debug("cam", QString("Queued axis=%1 delta=%2 target pan=%3 tilt=%4")
                  .arg(axis == CameraAxis::Pan ? "pan" : "tilt").arg(delta)
                  .arg(camServo_->panAngle()).arg(camServo_->tiltAngle()));
}

int16_t RobotCore::cameraPan() const  { return camServo_ ? camServo_->panAngle()  : 0; }
int16_t RobotCore::cameraTilt() const { return camServo_ ? camServo_->tiltAngle() : 0; }

void RobotCore::pollSensors() {
    double d = us_->distanceCm();
    lastDistCm_ = d;
    bool nearObstacle = (d < cfg_.usObstacleCm);
    obstacleNear_ = nearObstacle;

    if (cfg_.usLogReadings && usHc_) {
        const int st = static_cast<int>(usHc_->lastStatus());
        const bool periodic = !usLogTimer_.isValid() || usLogTimer_.elapsed() >= 1000;
        if (periodic || st != lastUsLogStatus_ || std::abs(d - lastUsLogCm_) >= 1.0) {
            const double raw = usHc_->lastRawCm();
            logger_.debug("us", QString("raw=%1cm status=%2 dist=%3cm near=%4 blocked=%5 streak=%6 jump=%7")
                .arg(raw < 0.0 ? QString("N/A") : QString::number(raw, 'f', 1))
                .arg(HcSr04Sensor::statusName(usHc_->lastStatus()))
                .arg(d, 0, 'f', 1)
                .arg(nearObstacle ? 1 : 0)
                .arg(manualBlocked_.load() ? 1 : 0)
                .arg(usHc_->invalidStreak())
                .arg(usHc_->farJumpCount()));
            lastUsLogCm_ = d;
            lastUsLogStatus_ = st;
            if (periodic) usLogTimer_.restart();
            logger_.flush();
        }
    }

    RobotMode m = mode_;


    if (m == RobotMode::Manual) {
        bool wasBlocked = manualBlocked_.load();
        const bool usValid = usHc_ && usHc_->lastStatus() == HcSr04Sensor::Status::Valid;
        if (usValid && nearObstacle) {
            manualBlocked_ = true;
            manualClearCount_ = 0;
        } else if (usValid && d > cfg_.usObstacleCm * 1.3) {
            // Снимаем блокировку только после нескольких подряд «чистых»
            // замеров: одиночный выброс 400 см не должен её ронять.
            if (++manualClearCount_ >= 2) manualBlocked_ = false;
        } else {
            // Нет валидного эха (стена под углом, провод, тайм-аут) —
            // блокировку НЕ снимаем: иначе робот едет в стену, которую
            // датчик на мгновение потерял.
            manualClearCount_ = 0;
        }

        bool nowBlocked = manualBlocked_.load();
        if (nowBlocked != wasBlocked) {
            blockNoticeShown_ = false;
            if (nowBlocked && !manualUnlock_.load()) {
                comm_->broadcastEvent(proto::EVT_OBSTACLE, {{"dist", d}});
            } else if (!nowBlocked) {
                logger_.info("core", QString("Manual block cleared (dist=%1 cm)").arg(d, 0, 'f', 1));
            }
        }
        if (nowBlocked && !manualUnlock_.load() &&
            lastAppliedDir_ != MoveDirection::Stop) {
            holdDir_ = MoveDirection::Stop;
            holdDuty_ = 0;
            lastAppliedDir_ = MoveDirection::Stop;
            lastAppliedDuty_ = 0;
            motor_->stop();
            led_->showStop();
            logger_.warn("core", QString("STOP: obstacle at %1 cm (manual blocked, Unlock to override)")
                         .arg(d, 0, 'f', 1));
        }
        sensorTimer_.start(sensorTimer_.interval());
        return;
    }

    if (m == RobotMode::ThereAndBack) {
        if (tabPhase_ == TabPhase::Forward) {
            if (nearObstacle) tabForwardDone("wall");
        } else if (tabPhase_ == TabPhase::Back) {

            checkAutonomousObstacle("there-and-back", true);
        }
    } else if (m == RobotMode::Batch) {
        if (batchPhase_ == BatchPhase::Moving) {
            if (nearObstacle) batchForwardDone("wall");
        } else if (batchPhase_ == BatchPhase::Turning) {
            checkAutonomousObstacle("batch", false);
        }
    }

    sensorTimer_.start(sensorTimer_.interval());
}


void RobotCore::checkAutonomousObstacle(const char* tag, bool hardClose) {
    const double d = lastDistCm_.load();
    if (!obstacleNear_.load()) {
        obstacleGuardArmed_ = true;
        obstacleAbortCount_ = 0;
        return;
    }

    const int count = ++obstacleAbortCount_;
    if (count < 2) return;
    if (hardClose && d < cfg_.usObstacleCm * 0.5) {
        abortMotionForObstacle(tag);
        return;
    }
    if (obstacleGuardArmed_) abortMotionForObstacle(tag);
}

void RobotCore::abortMotionForObstacle(const char* tag) {
    const double d = lastDistCm_.load();
    logger_.warn(tag, QString("Aborted: obstacle at %1 cm").arg(d, 0, 'f', 1));
    comm_->broadcastEvent(proto::EVT_OBSTACLE, {{"dist", d}});
    motor_->stop();
    holdDir_ = MoveDirection::Stop;
    holdDuty_ = 0;
    lastAppliedDir_ = MoveDirection::Stop;
    lastAppliedDuty_ = 0;
    if (mode_ == RobotMode::Batch) batchObstacleAbort_ = true;
    setMode(RobotMode::Idle);
}

void RobotCore::turnStep(bool left) {
    if (left) {
        motor_->turn90(true, turnLeftMs_.load());
    } else {
        motor_->turn90(false, turnRightMs_.load());
    }
}


void RobotCore::turnAsync(bool left, std::function<void()> done) {
    const int ms = left ? turnLeftMs_.load() : turnRightMs_.load();
    motor_->move(left ? MoveDirection::Left : MoveDirection::Right, 0);
    QTimer::singleShot(ms, this, [this, done = std::move(done)]{
        if (mode_ == RobotMode::ThereAndBack || mode_ == RobotMode::Batch) motor_->stop();
        if (done) done();
    });
}

void RobotCore::startThereAndBack() {
    if (mode_ == RobotMode::Emergency) {
        logger_.warn("tab", "There-and-back blocked: E-STOP");
        return;
    }
    setMode(RobotMode::ThereAndBack);
    tabPhase_ = TabPhase::Forward;
    obstacleGuardArmed_ = false;
    tabForwardMs_ = 0;
    tabStart_ = clk::now();
    const uint8_t duty = static_cast<uint8_t>(cfg_.defaultDuty);
    motor_->move(MoveDirection::Forward, duty);
    lastAppliedDir_ = MoveDirection::Forward;
    lastAppliedDuty_ = duty;
    led_->showDirection(MoveDirection::Forward);
    logger_.info("tab", QString("There-and-back: forward, max %1 ms").arg(cfg_.thereBackMaxForwardMs));

    QTimer::singleShot(cfg_.thereBackMaxForwardMs, this, [this]{
        tabForwardDone("timeout");
    });
}

void RobotCore::tabForwardDone(const char* why) {
    if (mode_ != RobotMode::ThereAndBack || tabPhase_ != TabPhase::Forward) return;
    tabPhase_ = TabPhase::Turning;
    obstacleGuardArmed_ = false;
    obstacleAbortCount_ = 0;
    motor_->stop();

    tabForwardMs_ = static_cast<int>(
        std::chrono::duration_cast<std::chrono::milliseconds>(clk::now() - tabStart_).count());
    const double cm = (tabForwardMs_ / 1000.0) * cfg_.cmPerSecAtDuty;
    logger_.info("tab", QString("There-and-back: %1 after %2 ms (~%3 cm) — turning 180")
                     .arg(why).arg(tabForwardMs_).arg(cm, 0, 'f', 1));

    turnAsync(false, [this]{
        if (mode_ != RobotMode::ThereAndBack || tabPhase_ != TabPhase::Turning) return;
        turnAsync(false, [this]{
            if (mode_ != RobotMode::ThereAndBack || tabPhase_ != TabPhase::Turning) return;
            tabPhase_ = TabPhase::Back;
            obstacleGuardArmed_ = false;
            obstacleAbortCount_ = 0;
            const uint8_t duty = static_cast<uint8_t>(cfg_.defaultDuty);
            motor_->move(MoveDirection::Forward, duty);
            lastAppliedDir_ = MoveDirection::Forward;
            lastAppliedDuty_ = duty;
            led_->showDirection(MoveDirection::Forward);
            logger_.info("tab", QString("There-and-back: returning forward for %1 ms").arg(tabForwardMs_));
            QTimer::singleShot(qMax(300, tabForwardMs_), this, &RobotCore::tabBackDone);
        });
    });
}

void RobotCore::tabBackDone() {
    if (mode_ != RobotMode::ThereAndBack || tabPhase_ != TabPhase::Back) return;
    const int ms = qMax(300, tabForwardMs_);
    tabPhase_ = TabPhase::Idle;
    obstacleGuardArmed_ = false;
    logger_.info("tab", "There-and-back: arrived at start point");
    comm_->broadcastEvent(proto::EVT_ARRIVED);
    setMode(RobotMode::Idle);
}


static const char* batchStepCode(proto::BatchStepType t) {
    switch (t) {
        case proto::BatchStepType::ForwardUntilWall: return "F";
        case proto::BatchStepType::TurnLeft:         return "L";
        case proto::BatchStepType::TurnRight:        return "R";
    }
    return "F";
}

static const char* batchStepName(proto::BatchStepType t) {
    switch (t) {
        case proto::BatchStepType::ForwardUntilWall: return "forward until wall";
        case proto::BatchStepType::TurnLeft:         return "turn left";
        case proto::BatchStepType::TurnRight:        return "turn right";
    }
    return "?";
}

void RobotCore::startBatch(const std::vector<proto::BatchStep>& steps) {
    if (mode_ == RobotMode::Emergency) {
        logger_.warn("batch", "Batch blocked: E-STOP");
        comm_->broadcastEvent(proto::EVT_BATCH_DONE, {{"ok", false}, {"reason", "estop"}});
        return;
    }
    if (steps.empty()) {
        logger_.warn("batch", "Empty batch ignored");
        return;
    }
    if (batchRunning_.exchange(true)) {
        logger_.warn("batch", "Replacing running batch");
    }
    ++batchGen_;   // все колбэки/таймеры предыдущего сценария станут недействительными
    batchSteps_ = steps;
    batchIdx_ = 0;
    batchObstacleAbort_ = false;
    setMode(RobotMode::Batch);
    obstacleGuardArmed_ = false;
    logger_.info("batch", QString("Batch started: %1 step(s)").arg(batchSteps_.size()));
    runBatchStep();
}

void RobotCore::runBatchStep() {
    if (mode_ != RobotMode::Batch) return;
    if (batchIdx_ >= batchSteps_.size()) { finishBatch(); return; }

    const proto::BatchStepType type = batchSteps_[batchIdx_].type;
    const int index = static_cast<int>(batchIdx_);
    const int total = static_cast<int>(batchSteps_.size());
    const uint32_t gen = batchGen_.load();
    comm_->broadcastEvent(proto::EVT_BATCH_STEP, {
        {"index", index}, {"total", total}, {"step", batchStepCode(type)}});
    logger_.info("batch", QString("Step %1/%2: %3").arg(index + 1).arg(total)
                              .arg(batchStepName(type)));

    // В начале шага рядом может быть стена, к которой мы только что подъехали:
    // guard взводится после первого чистого замера.
    obstacleGuardArmed_ = false;
    obstacleAbortCount_ = 0;

    if (type == proto::BatchStepType::ForwardUntilWall) {
        batchPhase_ = BatchPhase::Moving;
        batchStepStart_ = clk::now();
        const uint8_t duty = static_cast<uint8_t>(cfg_.defaultDuty);
        motor_->move(MoveDirection::Forward, duty);
        lastAppliedDir_ = MoveDirection::Forward;
        lastAppliedDuty_ = duty;
        led_->showDirection(MoveDirection::Forward);

        const std::size_t idx = batchIdx_;
        QTimer::singleShot(cfg_.batchMaxForwardMs, this, [this, idx, gen]{
            if (mode_ != RobotMode::Batch || batchGen_.load() != gen
                || batchIdx_ != idx || batchPhase_ != BatchPhase::Moving) return;
            batchForwardDone("timeout");
        });
    } else {
        batchPhase_ = BatchPhase::Turning;
        motor_->stop();
        lastAppliedDir_ = MoveDirection::Stop;
        lastAppliedDuty_ = 0;
        const bool left = (type == proto::BatchStepType::TurnLeft);
        led_->showDirection(left ? MoveDirection::Left : MoveDirection::Right);
        turnAsync(left, [this, gen]{
            if (batchGen_.load() != gen) return;
            nextBatchStep();
        });
    }
}

void RobotCore::batchForwardDone(const char* why) {
    if (mode_ != RobotMode::Batch || batchPhase_ != BatchPhase::Moving) return;
    batchPhase_ = BatchPhase::Idle;
    motor_->stop();
    lastAppliedDir_ = MoveDirection::Stop;
    lastAppliedDuty_ = 0;
    led_->showStop();

    auto elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(
        clk::now() - batchStepStart_).count();
    const double cm = (elapsedMs / 1000.0) * cfg_.cmPerSecAtDuty;
    logger_.info("batch", QString("Forward done (%1) after %2 ms (~%3 cm)")
                              .arg(why).arg(elapsedMs).arg(cm, 0, 'f', 1));
    nextBatchStep();
}

void RobotCore::nextBatchStep() {
    if (mode_ != RobotMode::Batch) return;
    ++batchIdx_;
    if (batchIdx_ >= batchSteps_.size()) { finishBatch(); return; }
    runBatchStep();
}

void RobotCore::finishBatch() {
    if (mode_ != RobotMode::Batch) return;
    ++batchGen_;
    batchRunning_ = false;   // штатное завершение — setMode не должен слать abort
    batchPhase_ = BatchPhase::Idle;
    obstacleGuardArmed_ = false;
    motor_->stop();
    lastAppliedDir_ = MoveDirection::Stop;
    lastAppliedDuty_ = 0;
    led_->showIdle();
    logger_.info("batch", "Batch finished");
    comm_->broadcastEvent(proto::EVT_BATCH_DONE, {{"ok", true}, {"reason", "done"}});
    batchSteps_.clear();
    batchIdx_ = 0;
    setMode(RobotMode::Idle);
}

void RobotCore::emergencyStop() {
    if (motor_) motor_->stop();
    if (led_) led_->showStop();
    holdDir_ = MoveDirection::Stop;
    holdDuty_ = 0;
    lastAppliedDir_ = MoveDirection::Stop;
    lastAppliedDuty_ = 0;
    mode_ = RobotMode::Emergency;
    logger_.error("core", "EMERGENCY STOP");
    comm_->broadcastEvent("estop");
}

// Потеря связи (heartbeat или обрыв TCP): камера продолжает работать и пишет
// видео на SD, робот коротко отъезжает назад и останавливается — вместо
// полного «возврата домой».
void RobotCore::onLinkLost() {
    startRecording("link lost");

    if (mode_ == RobotMode::Emergency) {
        logger_.warn("core", "Link lost while E-STOP — recording only, no motion");
        return;
    }

    // «Туда и обратно» и пакетный сценарий — автономные манёвры: доводим их
    // до конца даже без связи (робот сам доедет и завершит последовательность).
    if (mode_ == RobotMode::ThereAndBack || mode_ == RobotMode::Batch) {
        linkLossActive_ = true;
        logger_.warn("core", QString("Link lost during %1 — finishing maneuver, recording continues")
                                .arg(modeToString(mode_)));
        return;
    }

    if (linkLossActive_.exchange(true)) {
        logger_.warn("core", "Link loss already handled — recording continues");
        return;
    }

    if (mode_ != RobotMode::Idle) setMode(RobotMode::Idle);   // отменяет текущий режим

    int duty = cfg_.defaultDuty;
    motor_->move(MoveDirection::Backward, static_cast<uint8_t>(duty));
    lastAppliedDir_ = MoveDirection::Backward;
    lastAppliedDuty_ = static_cast<uint8_t>(duty);
    led_->showDirection(MoveDirection::Backward);
    logger_.warn("core", QString("Link lost: reversing for %1 ms").arg(cfg_.linkLossReverseMs));

    QTimer::singleShot(cfg_.linkLossReverseMs, this, [this]{
        motor_->stop();
        holdDir_ = MoveDirection::Stop;
        holdDuty_ = 0;
        lastAppliedDir_ = MoveDirection::Stop;
        lastAppliedDuty_ = 0;
        led_->showIdle();
        logger_.info("core", "Link loss reverse finished, robot stopped");
    });
}

void RobotCore::startRecording(const QString& reason) {
    if (!camera_ || camera_->isRecording()) return;
    camera_->setRecording(true);
    logger_.warn("cam", QString("Recording to SD started (%1)").arg(reason));
}

void RobotCore::updateTelemetry() {
    proto::Telemetry t;
    t.mode = mode_.load();
    t.ultrasonicCm = lastDistCm_.load();
    t.obstacleNear = obstacleNear_.load();
    t.cameraPanDeg  = cameraPan();
    t.cameraTiltDeg = cameraTilt();
    t.framesSent    = camera_ ? camera_->framesSent() : 0;
    t.logSeq        = logger_.sequence();
    t.manualBlocked  = manualBlocked_.load();
    t.manualUnlocked = manualUnlock_.load();
    if (mode_ == RobotMode::Batch) {
        t.batchIdx   = static_cast<int>(batchIdx_) + 1;   // 1-based для UI
        t.batchTotal = static_cast<int>(batchSteps_.size());
    }
    comm_->broadcastTelemetry(t);
    emit telemetryReady();
}

}
