#pragma once

#include "../Config.h"
#include "RecordingStore.h"
#include <QObject>
#include <QThread>
#include <atomic>
#include <functional>

namespace rc {

struct VideoQualityState {
    enum Tier { High, Mid, Low } tier{High};
    int   jpegQuality{95};
    double scale{1.0};
    int   width{320};
    int   height{240};
};

class CameraService : public QObject {
    Q_OBJECT
public:
    CameraService(const Config& cfg, QObject* parent = nullptr);
    ~CameraService();

    void start();
    void stop();
    void setClientEndpoint(const QString& host, uint16_t port);
    void reportNetworkMetrics(int rttMs, int lossPct);
    VideoQualityState currentQuality() const { return quality_; }
    uint32_t framesSent() const { return framesSent_.load(); }

    // Запись кадров на SD (включается при потере связи).
    void setRecording(bool on);
    bool isRecording() const { return store_.enabled(); }
    QList<RecordingInfo> listRecordings() const { return store_.list(); }
    QByteArray readRecordingChunk(const QString& name, qint64 off, int len, qint64* total) const {
        return store_.readChunk(name, off, len, total);
    }
    // Удаление записей с SD-карты; возвращает число удалённых файлов.
    int deleteRecording(const QString& name) { return store_.remove(name); }
    int deleteAllRecordings() { return store_.removeAll(); }

signals:
    void qualityChanged(int tier, int quality, int w, int h);
    void error(const QString& msg);

private:
    void runCapture();
    void adapt();

    Config cfg_;
    RecordingStore store_;
    std::atomic_bool running_{false};
    QThread* thread_{nullptr};
    QString clientHost_;
    uint16_t clientPort_{0};
    std::atomic_uint32_t framesSent_{0};
    VideoQualityState quality_;
    int lastRttMs_{0};
    int lastLossPct_{0};
    int badSamples_{0};
    int goodSamples_{0};
};

}
