#pragma once

#include <QByteArray>
#include <QFile>
#include <QList>
#include <QMutex>
#include <QString>
#include <atomic>

namespace rc {

// Хранилище записей видео на SD-карте робота.

struct RecordingInfo {
    QString name;
    qint64  size{0};
};

class RecordingStore {
public:
    RecordingStore(QString dir, int maxFileMB, int maxFiles);

    void setEnabled(bool on, int fps);
    bool enabled() const { return enabled_.load(); }

    bool append(const char* data, int len);

    QList<RecordingInfo> list() const;

    QByteArray readChunk(const QString& name, qint64 off, int len, qint64* total) const;

    int remove(const QString& name);
    int removeAll();

private:
    void openNextLocked(int fps);
    void closeLocked();
    void cleanupLocked();

    QString dir_;
    qint64 maxBytes_{0};
    int    maxFiles_{0};
    int    fps_{8};
    std::atomic_bool enabled_{false};

    mutable QMutex mutex_;
    QFile   file_;
    QString baseName_;
    int     roll_{0};
};

}
