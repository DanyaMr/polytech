#pragma once

#include <QJsonObject>
#include <QString>
#include <cstdint>
#include <string>

namespace rc {

struct MotorPins {
    int in1; int in2; int pwm;
    bool reverse{false};
    int dutyScale{100};
    bool oneWay{false};
};

struct Config {
    int      pwmFreqHz{100};
    int      defaultDuty{80};
    int      turn90Ms{450};
    int      turn90LeftMs{450};
    int      turn90RightMs{450};
    int      motorTrimPct{0};
    int      motorTrimBackPct{0};
    double   cmPerSecAtDuty{22.0};

    MotorPins leftFront{20,21,0};
    MotorPins leftRear{22,23,1};
    MotorPins rightFront{24,25,12};
    MotorPins rightRear{26,27,13};

    int      usTrig{14};
    int      usEcho{4};
    int      usPollMs{100};
    double   usObstacleCm{20.0};
    double   usMaxCm{400.0};
    int      usTimeoutUs{50000};
    bool     usLogReadings{false};

    int      camPanPin{6};
    int      camTiltPin{7};
    int      camPwmFreq{50};
    int      panMin{30},  panMax{150},  panInit{90};
    int      tiltMin{40}, tiltMax{140}, tiltInit{90};
    int      camStepDeg{20};
    int      camStepDelayMs{60};

    int      ledSclk{4}, ledDio{14};
    bool     ledRotate90{true};
    bool     ledMirrorH{false};
    bool     ledMirrorV{false};
    int      ledOffsetCols{0};
    int      oledI2cAddr{0x3C};

    uint16_t ctrlPort{5051};
    uint16_t videoPort{5052};
    uint16_t telemPort{5053};
    int      hbTimeoutMs{3000};
    int      hbIntervalMs{500};

    int      camDevice{0};
    int      camWidth{320}, camHeight{240};
    int      camFps{25};
    int      jpgQualityHigh{95}, jpgQualityMid{70}, jpgQualityLow{50};
    double   scaleHigh{1.0}, scaleMid{0.75}, scaleLow{0.5};
    int      adaptRttMs{150};
    int      adaptLossPct{10};

    int      logRingSize{4096};
    std::string logFilePath{"/var/log/robotcar.log"};
    int      logFlushMs{1000};
    bool     logStreamToMac{true};

    // Запись видео на SD при потере связи (см. CameraService/RecordingStore).
    std::string recordingsDir{"recordings"};
    int      recordFps{8};
    int      jpgQualityRecord{60};
    int      recMaxFileMB{200};
    int      recMaxFiles{10};

    // Поведение при потере связи и в режиме «туда-и-обратно».
    int      linkLossReverseMs{2000};
    int      thereBackMaxForwardMs{20000};
    // Максимум движения вперёд на одном шаге пакетного сценария.
    int      batchMaxForwardMs{20000};

    static Config loadFromFile(const QString& path);
    static Config loadDefault();
    static MotorPins parseMotor(const QJsonObject& o);
};

}
