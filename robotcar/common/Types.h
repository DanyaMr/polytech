#pragma once

#include <cstdint>
#include <chrono>

namespace rc {

enum class RobotMode : uint8_t {
    Idle        = 0,
    Manual      = 1,

    Emergency   = 4,
    ThereAndBack= 5,
    Batch       = 6,   // пакетный сценарий: шаги «вперёд до стены» / повороты
};

inline const char* modeToString(RobotMode m) {
    switch (m) {
        case RobotMode::Idle:        return "Idle";
        case RobotMode::Manual:      return "Manual";
        case RobotMode::Emergency:   return "Emergency";
        case RobotMode::ThereAndBack:return "ThereAndBack";
        case RobotMode::Batch:       return "Batch";
    }
    return "?";
}

enum class MoveDirection : uint8_t {
    Forward = 0, Backward = 1, Left = 2, Right = 3, Stop = 4,
};

enum class CameraAxis : uint8_t { Pan = 0, Tilt = 1 };

enum class LogLevel : uint8_t { Debug = 0, Info = 1, Warn = 2, Error = 3 };

inline const char* levelTag(LogLevel l) {
    switch (l) {
        case LogLevel::Debug: return "DBG";
        case LogLevel::Info:  return "INF";
        case LogLevel::Warn:  return "WRN";
        case LogLevel::Error: return "ERR";
    }
    return "?";
}

}
