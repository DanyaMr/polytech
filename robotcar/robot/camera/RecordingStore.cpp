#include "RecordingStore.h"
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QMutexLocker>
#include <QtEndian>
#include <cstring>

namespace rc {

static const char MAGIC[4] = {'R', 'C', 'V', '1'};

RecordingStore::RecordingStore(QString dir, int maxFileMB, int maxFiles)
    : dir_(std::move(dir)), maxBytes_(qMax(1, maxFileMB) * 1024LL * 1024LL),
      maxFiles_(qMax(1, maxFiles)) {
    QDir().mkpath(dir_);
}

void RecordingStore::setEnabled(bool on, int fps) {
    QMutexLocker lock(&mutex_);
    if (on == enabled_.load()) return;
    enabled_ = on;
    if (on) {
        fps_ = qBound(1, fps, 60);
        baseName_ = "rec_" + QDateTime::currentDateTime().toString("yyyyMMdd_HHmmss");
        roll_ = 0;
        cleanupLocked();
    } else {
        closeLocked();
    }
}

void RecordingStore::openNextLocked(int fps) {
    QString name = baseName_ + (roll_ > 0 ? QString("_%1").arg(roll_ + 1) : QString()) + ".rcv";
    file_.setFileName(dir_ + "/" + name);
    if (!file_.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        file_.setFileName(QString());
        return;
    }
    char header[8];
    std::memcpy(header, MAGIC, 4);
    header[4] = static_cast<char>(qBound(1, fps, 60));
    header[5] = 0;
    header[6] = 0;
    header[7] = 0;
    file_.write(header, 8);
    cleanupLocked();
}

void RecordingStore::closeLocked() {
    if (file_.isOpen()) file_.close();
}

void RecordingStore::cleanupLocked() {
    QDir d(dir_);
    auto old = d.entryList({"*.rcv"}, QDir::Files, QDir::Name);   // по имени = по времени
    while (old.size() > maxFiles_) {
        d.remove(old.takeFirst());
    }
}

bool RecordingStore::append(const char* data, int len) {
    if (len <= 0 || !enabled_.load()) return false;
    QMutexLocker lock(&mutex_);
    if (!file_.isOpen()) {
        openNextLocked(fps_);
        if (!file_.isOpen()) return false;
    }
    if (file_.size() + 4 + len > maxBytes_) {
        closeLocked();
        ++roll_;
        openNextLocked(fps_);
        if (!file_.isOpen()) return false;
    }
    char sizeBuf[4];
    qToLittleEndian(static_cast<quint32>(len), sizeBuf);
    if (file_.write(sizeBuf, 4) != 4) return false;
    return file_.write(data, len) == len;
}

QList<RecordingInfo> RecordingStore::list() const {
    QMutexLocker lock(&mutex_);
    QList<RecordingInfo> out;
    QDir d(dir_);
    auto names = d.entryList({"*.rcv"}, QDir::Files | QDir::Readable, QDir::Name);
    for (auto it = names.crbegin(); it != names.crend(); ++it) {   // новые сверху
        out.append({*it, QFileInfo(d, *it).size()});
    }
    return out;
}

// Защита от путей вида "../../etc/passwd".
static bool isSafeName(const QString& name) {
    return !name.isEmpty() && !name.contains('/') && !name.contains('\\') && !name.contains("..");
}

QByteArray RecordingStore::readChunk(const QString& name, qint64 off, int len, qint64* total) const {    if (total) *total = -1;
    // Защита от путей вида "../../etc/passwd".
    if (!isSafeName(name)) {
        return {};
    }
    QMutexLocker lock(&mutex_);
    QFile f(dir_ + "/" + name);
    if (!f.open(QIODevice::ReadOnly)) return {};
    if (total) *total = f.size();
    if (off < 0 || off > f.size() || len <= 0) return {};
    if (f.seek(off)) return f.read(qMin<qint64>(len, f.size() - off));
    return {};
}

int RecordingStore::remove(const QString& name) {
    if (!isSafeName(name)) return 0;
    QMutexLocker lock(&mutex_);
    // Текущий пишущийся файл не удаляем — он ещё открыт.
    if (file_.isOpen() && file_.fileName().endsWith('/' + name)) return 0;
    QFile f(dir_ + "/" + name);
    if (!f.exists()) return 0;
    return f.remove() ? 1 : 0;
}

int RecordingStore::removeAll() {
    QMutexLocker lock(&mutex_);
    QDir d(dir_);
    auto names = d.entryList({"*.rcv"}, QDir::Files, QDir::Name);
    int deleted = 0;
    for (const auto& n : names) {
        if (file_.isOpen() && file_.fileName().endsWith('/' + n)) continue;
        if (d.remove(n)) ++deleted;
    }
    return deleted;
}

}
