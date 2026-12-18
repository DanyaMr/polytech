#include "Config.h"
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QDebug>

namespace rc {

MotorPins Config::parseMotor(const QJsonObject& o) {
    return {o.value("in1").toInt(), o.value("in2").toInt(), o.value("pwm").toInt(),
            o.value("reverse").toBool(false),
            o.value("dutyScale").toInt(100),
            o.value("oneWay").toBool(false)};
}

Config Config::loadDefault() {
    Config c;
    return c;
}

Config Config::loadFromFile(const QString& path) {
    Config c = loadDefault();
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        qWarning() << "Config: cannot open" << path << "- using defaults";
        return c;
    }
    auto doc = QJsonDocument::fromJson(f.readAll());
    if (!doc.isObject()) { qWarning() << "Config: invalid JSON"; return c; }
    auto root = doc.object();

    if (auto m = root.value("motors").toObject(); !m.isEmpty()) {
        c.pwmFreqHz      = m.value("pwmFreqHz").toInt(c.pwmFreqHz);
        c.defaultDuty    = m.value("defaultDuty").toInt(c.defaultDuty);
        c.turn90Ms       = m.value("turn90Ms").toInt(c.turn90Ms);
        c.turn90LeftMs   = m.value("turn90LeftMs").toInt(c.turn90LeftMs);
        c.turn90RightMs  = m.value("turn90RightMs").toInt(c.turn90RightMs);
        c.motorTrimPct   = m.value("motorTrimPct").toInt(c.motorTrimPct);
        c.motorTrimBackPct = m.value("motorTrimBackPct").toInt(c.motorTrimBackPct);
        c.cmPerSecAtDuty = m.value("cmPerSecondAt80").toDouble(c.cmPerSecAtDuty);
        c.leftRear   = parseMotor(m.value("leftRear").toObject());
        c.leftFront  = parseMotor(m.value("leftFront").toObject());
        c.rightRear  = parseMotor(m.value("rightRear").toObject());
        c.rightFront = parseMotor(m.value("rightFront").toObject());
    }
    if (auto u = root.value("ultrasonic").toObject(); !u.isEmpty()) {
        c.usTrig      = u.value("trig").toInt(c.usTrig);
        c.usEcho      = u.value("echo").toInt(c.usEcho);
        c.usPollMs    = u.value("pollMs").toInt(c.usPollMs);
        c.usObstacleCm= u.value("obstacleCm").toDouble(c.usObstacleCm);
        c.usMaxCm     = u.value("maxValidCm").toDouble(c.usMaxCm);
        c.usTimeoutUs = u.value("timeoutUs").toInt(c.usTimeoutUs);
        c.usLogReadings = u.value("logReadings").toBool(c.usLogReadings);
    }
    if (auto s = root.value("cameraServo").toObject(); !s.isEmpty()) {
        c.camPanPin  = s.value("panPin").toInt(c.camPanPin);
        c.camTiltPin = s.value("tiltPin").toInt(c.camTiltPin);
        c.camPwmFreq = s.value("pwmFreqHz").toInt(c.camPwmFreq);
        c.panMin = s.value("panMin").toInt(c.panMin);
        c.panMax = s.value("panMax").toInt(c.panMax);
        c.panInit= s.value("panInit").toInt(c.panInit);
        c.tiltMin= s.value("tiltMin").toInt(c.tiltMin);
        c.tiltMax= s.value("tiltMax").toInt(c.tiltMax);
        c.tiltInit=s.value("tiltInit").toInt(c.tiltInit);
        c.camStepDeg     = s.value("stepDeg").toInt(c.camStepDeg);
        c.camStepDelayMs = s.value("stepDelayMs").toInt(c.camStepDelayMs);
    }
    if (auto l = root.value("ledMatrix").toObject(); !l.isEmpty()) {
        c.ledSclk      = l.value("sclk").toInt(c.ledSclk);
        c.ledDio       = l.value("dio").toInt(c.ledDio);
        c.ledRotate90  = l.value("rotate90").toBool(c.ledRotate90);
        c.ledMirrorH   = l.value("mirrorH").toBool(c.ledMirrorH);
        c.ledMirrorV   = l.value("mirrorV").toBool(c.ledMirrorV);
        c.ledOffsetCols = l.value("offsetCols").toInt(c.ledOffsetCols);
    }
    if (auto o = root.value("oled").toObject(); !o.isEmpty()) {
        QString a = o.value("i2cAddr").toString("0x3C");
        c.oledI2cAddr = a.toInt(nullptr, 16);
    }
    if (auto n = root.value("network").toObject(); !n.isEmpty()) {
        c.ctrlPort  = static_cast<uint16_t>(n.value("ctrlPort").toInt(c.ctrlPort));
        c.videoPort = static_cast<uint16_t>(n.value("videoPort").toInt(c.videoPort));
        c.telemPort = static_cast<uint16_t>(n.value("telemPort").toInt(c.telemPort));
        c.hbTimeoutMs = n.value("heartbeatTimeoutMs").toInt(c.hbTimeoutMs);
        c.hbIntervalMs= n.value("heartbeatIntervalMs").toInt(c.hbIntervalMs);
    }
    if (auto cam = root.value("camera").toObject(); !cam.isEmpty()) {
        c.camDevice = cam.value("deviceIndex").toInt(c.camDevice);
        c.camWidth  = cam.value("width").toInt(c.camWidth);
        c.camHeight = cam.value("height").toInt(c.camHeight);
        c.camFps    = cam.value("fps").toInt(c.camFps);
        c.jpgQualityHigh = cam.value("jpegQualityHigh").toInt(c.jpgQualityHigh);
        c.jpgQualityMid  = cam.value("jpegQualityMid").toInt(c.jpgQualityMid);
        c.jpgQualityLow  = cam.value("jpegQualityLow").toInt(c.jpgQualityLow);
        c.scaleHigh = cam.value("scaleHigh").toDouble(c.scaleHigh);
        c.scaleMid  = cam.value("scaleMid").toDouble(c.scaleMid);
        c.scaleLow  = cam.value("scaleLow").toDouble(c.scaleLow);
        c.adaptRttMs = cam.value("adaptRttMs").toInt(c.adaptRttMs);
        c.adaptLossPct = cam.value("adaptLossPct").toInt(c.adaptLossPct);
    }
    if (auto lg = root.value("logging").toObject(); !lg.isEmpty()) {
        c.logRingSize = lg.value("ringBufferSize").toInt(c.logRingSize);
        c.logFilePath = lg.value("filePath").toString(QString::fromStdString(c.logFilePath)).toStdString();
        c.logFlushMs  = lg.value("flushIntervalMs").toInt(c.logFlushMs);
        c.logStreamToMac = lg.value("streamToMac").toBool(c.logStreamToMac);
    }
    if (auto r = root.value("recording").toObject(); !r.isEmpty()) {
        c.recordingsDir   = r.value("dir").toString(QString::fromStdString(c.recordingsDir)).toStdString();
        c.recordFps       = r.value("fps").toInt(c.recordFps);
        c.jpgQualityRecord= r.value("jpegQuality").toInt(c.jpgQualityRecord);
        c.recMaxFileMB    = r.value("maxFileMB").toInt(c.recMaxFileMB);
        c.recMaxFiles     = r.value("maxFiles").toInt(c.recMaxFiles);
    }
    if (auto b = root.value("behavior").toObject(); !b.isEmpty()) {
        c.linkLossReverseMs      = b.value("linkLossReverseMs").toInt(c.linkLossReverseMs);
        c.thereBackMaxForwardMs  = b.value("thereBackMaxForwardMs").toInt(c.thereBackMaxForwardMs);
        c.batchMaxForwardMs      = b.value("batchMaxForwardMs").toInt(c.batchMaxForwardMs);
    }
    return c;
}

}
