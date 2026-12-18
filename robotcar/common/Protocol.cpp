#include "Protocol.h"
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QString>
#include <utility>

namespace rc::proto {

static const char* dirStr(MoveDirection d) {
    switch (d) {
        case MoveDirection::Forward:  return "F";
        case MoveDirection::Backward: return "B";
        case MoveDirection::Left:     return "L";
        case MoveDirection::Right:    return "R";
        case MoveDirection::Stop:     return "S";
    }
    return "S";
}

static const char* batchStepStr(BatchStepType t) {
    switch (t) {
        case BatchStepType::ForwardUntilWall: return "F";
        case BatchStepType::TurnLeft:         return "L";
        case BatchStepType::TurnRight:        return "R";
    }
    return "F";
}

static bool batchStepFromStr(const QString& s, BatchStepType& out) {
    if (s == "F") { out = BatchStepType::ForwardUntilWall; return true; }
    if (s == "L") { out = BatchStepType::TurnLeft;         return true; }
    if (s == "R") { out = BatchStepType::TurnRight;        return true; }
    return false;
}

std::string serializeCommand(const Command& c) {
    QJsonObject o;
    std::visit([&](auto&& v) {
        using T = std::decay_t<decltype(v)>;
        if constexpr (std::is_same_v<T, CmdMove>) {
            o["t"] = "move"; o["dir"] = dirStr(v.dir); o["speed"] = v.speed;
        } else if constexpr (std::is_same_v<T, CmdCamera>) {
            o["t"] = "cam"; o["axis"] = (v.axis == CameraAxis::Pan ? "pan" : "tilt"); o["d"] = v.deltaDeg;
        } else if constexpr (std::is_same_v<T, CmdSetMode>) {
            o["t"] = "mode"; o["mode"] = static_cast<int>(v.mode);
        } else if constexpr (std::is_same_v<T, CmdEmergency>) {
            o["t"] = "estop";
        } else if constexpr (std::is_same_v<T, CmdRequestLogs>) {
            o["t"] = "reqlogs";
        } else if constexpr (std::is_same_v<T, CmdHeartbeat>) {
            o["t"] = "hb"; o["ts"] = QString::number(v.ts);
        } else if constexpr (std::is_same_v<T, CmdSetCameraBounds>) {
            o["t"] = "cambounds"; o["axis"] = (v.axis == CameraAxis::Pan ? "pan" : "tilt");
            o["min"] = v.minDeg; o["max"] = v.maxDeg;
        } else if constexpr (std::is_same_v<T, CmdNetMetrics>) {
            o["t"] = "net"; o["rtt"] = v.rttMs; o["loss"] = v.lossPct;
        } else if constexpr (std::is_same_v<T, CmdLed>) {
            o["t"] = "led"; o["p"] = v.pattern;
        } else if constexpr (std::is_same_v<T, CmdSetTurnTime>) {
            o["t"] = "turntime"; o["l"] = v.leftMs; o["r"] = v.rightMs;
        } else if constexpr (std::is_same_v<T, CmdTurn90>) {
            o["t"] = "turn90"; o["left"] = v.left;
        } else if constexpr (std::is_same_v<T, CmdSetTrim>) {
            o["t"] = "trim"; o["pct"] = v.pct; o["back"] = v.back;
        } else if constexpr (std::is_same_v<T, CmdSetManualUnlock>) {
            o["t"] = "unlock"; o["on"] = v.on;
        } else if constexpr (std::is_same_v<T, CmdThereAndBack>) {
            o["t"] = "thereback";
        } else if constexpr (std::is_same_v<T, CmdBatchRun>) {
            o["t"] = "batch";
            QJsonArray arr;
            for (const auto& s : v.steps) arr.append(batchStepStr(s.type));
            o["steps"] = arr;
        } else if constexpr (std::is_same_v<T, CmdRecList>) {
            o["t"] = "reclist";
        } else if constexpr (std::is_same_v<T, CmdRecFetch>) {
            o["t"] = "recfetch"; o["name"] = QString::fromStdString(v.name);
            o["off"] = static_cast<qint64>(v.offset); o["len"] = v.len;
        } else if constexpr (std::is_same_v<T, CmdRecDelete>) {
            o["t"] = "recdelete"; o["name"] = QString::fromStdString(v.name);
            o["all"] = v.all;
        }
    }, c);
    return QJsonDocument(o).toJson(QJsonDocument::Compact).toStdString();
}

bool parseCommand(const std::string& json, Command& out) {
    auto doc = QJsonDocument::fromJson(QByteArray::fromStdString(json));
    if (!doc.isObject()) return false;
    auto o = doc.object();
    auto t = o.value("t").toString();
    if (t == "move") {
        auto d = o.value("dir").toString();
        MoveDirection dir = MoveDirection::Stop;
        if (d == "F") dir = MoveDirection::Forward;
        else if (d == "B") dir = MoveDirection::Backward;
        else if (d == "L") dir = MoveDirection::Left;
        else if (d == "R") dir = MoveDirection::Right;
        out = CmdMove{dir, static_cast<uint8_t>(o.value("speed").toInt(80))};
        return true;
    }
    if (t == "cam") {
        out = CmdCamera{o.value("axis").toString() == "pan" ? CameraAxis::Pan : CameraAxis::Tilt,
                        static_cast<int16_t>(o.value("d").toInt())};
        return true;
    }
    if (t == "mode") {
        int m = o.value("mode").toInt(-1);
        // 2 — бывший MazeAuto, 3 — бывший ReturnHome: режимы удалены,
        // такие команды игнорируем.
        if (m != 0 && m != 1 && m != 4 && m != 5) return false;
        out = CmdSetMode{static_cast<RobotMode>(m)};
        return true;
    }
    if (t == "estop")    { out = CmdEmergency{};  return true; }
    if (t == "reqlogs")  { out = CmdRequestLogs{}; return true; }
    if (t == "hb")       { out = CmdHeartbeat{static_cast<uint64_t>(o.value("ts").toString().toULongLong())}; return true; }
    if (t == "cambounds") {
        out = CmdSetCameraBounds{o.value("axis").toString() == "pan" ? CameraAxis::Pan : CameraAxis::Tilt,
                                 static_cast<int16_t>(o.value("min").toInt()),
                                 static_cast<int16_t>(o.value("max").toInt())};
        return true;
    }
    if (t == "net") {
        out = CmdNetMetrics{o.value("rtt").toInt(), o.value("loss").toInt()};
        return true;
    }
    if (t == "led") { out = CmdLed{o.value("p").toInt()}; return true; }
    if (t == "turntime") {
        out = CmdSetTurnTime{static_cast<uint16_t>(o.value("l").toInt(450)),
                             static_cast<uint16_t>(o.value("r").toInt(450))};
        return true;
    }
    if (t == "turn90") { out = CmdTurn90{o.value("left").toBool()}; return true; }
    if (t == "trim")   { out = CmdSetTrim{o.value("pct").toInt(), o.value("back").toInt()}; return true; }
    if (t == "unlock") { out = CmdSetManualUnlock{o.value("on").toBool()}; return true; }
    if (t == "thereback") { out = CmdThereAndBack{}; return true; }
    if (t == "batch") {
        auto arr = o.value("steps").toArray();
        if (arr.isEmpty() || arr.size() > 64) return false;
        std::vector<BatchStep> steps;
        steps.reserve(static_cast<size_t>(arr.size()));
        for (const auto& v : arr) {
            BatchStepType st;
            if (!batchStepFromStr(v.toString(), st)) return false;
            steps.push_back(BatchStep{st});
        }
        out = CmdBatchRun{std::move(steps)};
        return true;
    }
    if (t == "reclist")   { out = CmdRecList{};     return true; }
    if (t == "recfetch") {
        out = CmdRecFetch{o.value("name").toString().toStdString(),
                          static_cast<int64_t>(o.value("off").toDouble()),
                          static_cast<int32_t>(o.value("len").toInt(32768))};
        return true;
    }
    if (t == "recdelete") {
        out = CmdRecDelete{o.value("name").toString().toStdString(),
                           o.value("all").toBool()};
        return true;
    }
    return false;
}

std::string serializeTelemetry(const Telemetry& t) {
    QJsonObject o;
    o["mode"]      = static_cast<int>(t.mode);
    o["dist"]      = t.ultrasonicCm;
    o["obstacle"]  = t.obstacleNear;
    o["pan"]       = t.cameraPanDeg;
    o["tilt"]      = t.cameraTiltDeg;
    o["frames"]    = static_cast<int>(t.framesSent);
    o["logseq"]    = static_cast<int>(t.logSeq);
    o["batchIdx"]  = t.batchIdx;
    o["batchTotal"]= t.batchTotal;
    o["blocked"]   = t.manualBlocked;
    o["unlocked"]  = t.manualUnlocked;
    return QJsonDocument(o).toJson(QJsonDocument::Compact).toStdString();
}

bool parseTelemetry(const std::string& json, Telemetry& out) {
    auto doc = QJsonDocument::fromJson(QByteArray::fromStdString(json));
    if (!doc.isObject()) return false;
    auto o = doc.object();
    out.mode = static_cast<RobotMode>(o.value("mode").toInt());
    out.ultrasonicCm = o.value("dist").toDouble();
    out.obstacleNear = o.value("obstacle").toBool();
    out.cameraPanDeg = static_cast<int16_t>(o.value("pan").toInt());
    out.cameraTiltDeg = static_cast<int16_t>(o.value("tilt").toInt());
    out.framesSent = static_cast<uint32_t>(o.value("frames").toInt());
    out.logSeq = static_cast<uint32_t>(o.value("logseq").toInt());
    out.batchIdx = o.value("batchIdx").toInt(0);
    out.batchTotal = o.value("batchTotal").toInt(0);
    out.manualBlocked = o.value("blocked").toBool(false);
    out.manualUnlocked = o.value("unlocked").toBool(false);
    return true;
}

std::string serializeLogEvent(LogLevel level, const std::string& tag,
                              const std::string& msg, uint64_t ts) {
    QJsonObject o;
    o["type"]  = "log";
    o["level"] = static_cast<int>(level);
    o["tag"]   = QString::fromStdString(tag);
    o["msg"]   = QString::fromStdString(msg);
    o["ts"]    = QString::number(ts);
    return QJsonDocument(o).toJson(QJsonDocument::Compact).toStdString();
}

}
