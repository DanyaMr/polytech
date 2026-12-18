#pragma once

#include "Types.h"
#include <string>
#include <variant>
#include <vector>

namespace rc::proto {

constexpr uint16_t DEFAULT_CTRL_PORT = 5051;
constexpr uint16_t DEFAULT_VIDEO_PORT = 5052;
constexpr uint16_t DEFAULT_TELEM_PORT = 5053;

constexpr const char* EVT_OBSTACLE  = "obstacle";
constexpr const char* EVT_LOST_LINK = "lost_link";
constexpr const char* EVT_ARRIVED   = "arrived";

constexpr const char* EVT_REC_LIST  = "rec_list";   // {files:[{name,size}]}
constexpr const char* EVT_REC_CHUNK = "rec_chunk";  // {name,off,total,eof,data(base64)}
constexpr const char* EVT_REC_ERROR = "rec_error";  // {name,msg}
constexpr const char* EVT_REC_DELETED = "rec_deleted";  // {name,deleted,msg}

constexpr const char* EVT_BATCH_STEP = "batch_step";  // {index,total,step}
constexpr const char* EVT_BATCH_DONE = "batch_done";  // {ok,reason}

// Шаги пакетного сценария.
enum class BatchStepType : uint8_t {
    ForwardUntilWall = 0,   // "F"
    TurnLeft         = 1,   // "L"
    TurnRight        = 2,   // "R"
};

struct BatchStep {
    BatchStepType type{BatchStepType::ForwardUntilWall};
};

struct CmdMove        { MoveDirection dir; uint8_t speed; };
struct CmdCamera      { CameraAxis axis; int16_t deltaDeg; };
struct CmdSetMode     { RobotMode mode; };
struct CmdEmergency   {};
struct CmdRequestLogs {};
struct CmdHeartbeat   { uint64_t ts; };
struct CmdSetCameraBounds { CameraAxis axis; int16_t minDeg; int16_t maxDeg; };
struct CmdNetMetrics     { int rttMs; int lossPct; };
struct CmdLed           { int pattern; };
struct CmdSetTurnTime   { uint16_t leftMs; uint16_t rightMs; };
struct CmdTurn90        { bool left; };
struct CmdSetTrim       { int pct; int back = 0; };
struct CmdSetManualUnlock { bool on; };
struct CmdThereAndBack  {};                       // вперёд до стены → разворот → назад
struct CmdBatchRun      { std::vector<BatchStep> steps; };  // пакетный сценарий
struct CmdRecList       {};                       // список записей на роботе
struct CmdRecFetch      { std::string name; int64_t offset; int32_t len; };
struct CmdRecDelete     { std::string name; bool all = false; };  // удалить запись (или все)

using Command = std::variant<
    CmdMove, CmdCamera, CmdSetMode,
    CmdEmergency, CmdRequestLogs,
    CmdHeartbeat, CmdSetCameraBounds, CmdNetMetrics,
    CmdLed, CmdSetTurnTime, CmdTurn90, CmdSetTrim,
    CmdSetManualUnlock, CmdThereAndBack, CmdBatchRun, CmdRecList, CmdRecFetch, CmdRecDelete
>;

struct Telemetry {
    RobotMode      mode;
    double         ultrasonicCm;
    bool           obstacleNear;
    int16_t        cameraPanDeg;
    int16_t        cameraTiltDeg;
    uint32_t       framesSent;
    uint32_t       logSeq;
    int            batchIdx{0};    // текущий шаг сценария (0 = нет)
    int            batchTotal{0};
    bool           manualBlocked{false};   // Manual: препятствие удерживает стоп
    bool           manualUnlocked{false};  // Manual: блокировка снята кнопкой
};

std::string serializeCommand(const Command& c);
bool        parseCommand(const std::string& json, Command& out);

std::string serializeTelemetry(const Telemetry& t);
bool        parseTelemetry(const std::string& json, Telemetry& out);

std::string serializeLogEvent(LogLevel level, const std::string& tag,
                              const std::string& msg, uint64_t ts);

}
