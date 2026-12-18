#include "Logger.h"
#include <QDateTime>
#include <QDebug>

namespace rc {

Logger::Logger(size_t ringSize, const QString& filePath, QObject* parent)
    : QObject(parent), ringSize_(ringSize), filePath_(filePath) {
    ring_.reserve(static_cast<int>(std::min<size_t>(ringSize, 1024)));
    if (!filePath_.isEmpty()) {
        file_.setFileName(filePath_);
        if (file_.open(QIODevice::WriteOnly | QIODevice::Append)) {
            stream_.setDevice(&file_);
        }
    }
}

void Logger::log(LogLevel level, const QString& tag, const QString& msg) {
    uint32_t s = seq_.fetch_add(1) + 1;
    QString ts = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
    QString line = QString("[%1][%2][%3] %4").arg(ts).arg(levelTag(level)).arg(tag).arg(msg);

    {
        QMutexLocker l(&mutex_);
        if (static_cast<size_t>(ring_.size()) < ringSize_) ring_.push_back(line);
        else { ring_[static_cast<int>(head_)] = line; head_ = (head_ + 1) % ringSize_; }
        if (stream_.device()) { stream_ << line << '\n'; }
    }

    emit logArrived(level, tag, msg, s);

    uint64_t tsMs = QDateTime::currentMSecsSinceEpoch();
    std::string json = proto::serializeLogEvent(level, tag.toStdString(), msg.toStdString(), tsMs);
    emit logEventJson(QString::fromStdString(json));
    if (remoteSink_) remoteSink_(line);
}

QString Logger::snapshot() const {
    QMutexLocker l(&mutex_);
    return ring_.join('\n');
}

QVector<QString> Logger::dumpAll() const {
    QMutexLocker l(&mutex_);
    QVector<QString> out;
    out.reserve(ring_.size());
    for (size_t i = 0; i < ring_.size(); ++i) {
        size_t idx = (ring_.size() < ringSize_) ? i : ((head_ + i) % ringSize_);
        out.push_back(ring_[static_cast<int>(idx)]);
    }
    return out;
}

void Logger::flush() {
    QMutexLocker l(&mutex_);
    if (stream_.device()) stream_.flush();
}

}
