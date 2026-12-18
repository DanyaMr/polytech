#pragma once

#include "../../common/Types.h"
#include "../../common/Protocol.h"
#include <QObject>
#include <QString>
#include <QVector>
#include <QMutex>
#include <QFile>
#include <QTextStream>
#include <atomic>
#include <functional>

namespace rc {

class Logger : public QObject {
    Q_OBJECT
public:
    using SinkFn = std::function<void(const QString&)>;

    Logger(size_t ringSize, const QString& filePath, QObject* parent = nullptr);

    void log(LogLevel level, const QString& tag, const QString& msg);
    void debug(const QString& tag, const QString& msg) { log(LogLevel::Debug, tag, msg); }
    void info (const QString& tag, const QString& msg) { log(LogLevel::Info,  tag, msg); }
    void warn (const QString& tag, const QString& msg) { log(LogLevel::Warn,  tag, msg); }
    void error(const QString& tag, const QString& msg) { log(LogLevel::Error, tag, msg); }

    QString snapshot() const;
    QVector<QString> dumpAll() const;
    uint32_t sequence() const { return seq_.load(); }

    void setRemoteSink(SinkFn fn) { remoteSink_ = fn; }
    void flush();

signals:
    void logArrived(LogLevel level, const QString& tag, const QString& msg, uint32_t seq);
    void logEventJson(const QString& json);

private:
    size_t ringSize_;
    QString filePath_;
    mutable QMutex mutex_;
    QVector<QString> ring_;
    size_t head_{0};
    std::atomic_uint32_t seq_{0};
    QFile file_;
    QTextStream stream_;
    SinkFn remoteSink_;
};

}
