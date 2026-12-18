#include "CameraService.h"
#include <QUdpSocket>
#include <QHostAddress>
#include <QStandardPaths>
#include <opencv2/opencv.hpp>
#include <QDebug>

namespace rc {

CameraService::CameraService(const Config& cfg, QObject* parent)
    : QObject(parent), cfg_(cfg),
      store_(QString::fromStdString(cfg_.recordingsDir), cfg_.recMaxFileMB, cfg_.recMaxFiles) {
    quality_.jpegQuality = cfg_.jpgQualityHigh;
    quality_.scale       = cfg_.scaleHigh;
    quality_.width       = cfg_.camWidth;
    quality_.height      = cfg_.camHeight;
    quality_.tier        = VideoQualityState::High;
}

CameraService::~CameraService() { stop(); }

void CameraService::start() {
    if (running_) return;
    running_ = true;
    auto* t = QThread::create([this]{ runCapture(); });
    t->setObjectName("CameraCapture");
    connect(t, &QThread::finished, t, &QObject::deleteLater);
    t->start();
}

void CameraService::stop() {
    running_ = false;
    if (thread_) {
        thread_->quit();
        thread_->wait(2000);
    }
}

void CameraService::setClientEndpoint(const QString& host, uint16_t port) {
    clientHost_ = host;
    clientPort_ = port;
}

void CameraService::setRecording(bool on) {
    if (on == store_.enabled()) return;
    store_.setEnabled(on, cfg_.recordFps);
    qDebug() << "CameraService: recording" << (on ? "started" : "stopped")
             << "->" << QString::fromStdString(cfg_.recordingsDir);
}

void CameraService::reportNetworkMetrics(int rttMs, int lossPct) {
    lastRttMs_ = rttMs;
    lastLossPct_ = lossPct;
    adapt();
}

void CameraService::adapt() {
    bool bad = (lastRttMs_ > cfg_.adaptRttMs) || (lastLossPct_ > cfg_.adaptLossPct);
    if (bad) { ++badSamples_; goodSamples_ = 0; } else { ++goodSamples_; badSamples_ = 0; }

    auto oldTier = quality_.tier;
    if (badSamples_ >= 3) {
        if (quality_.tier == VideoQualityState::High) {
            quality_.tier = VideoQualityState::Mid;
            quality_.jpegQuality = cfg_.jpgQualityMid;
            quality_.scale = cfg_.scaleMid;
        } else if (quality_.tier == VideoQualityState::Mid) {
            quality_.tier = VideoQualityState::Low;
            quality_.jpegQuality = cfg_.jpgQualityLow;
            quality_.scale = cfg_.scaleLow;
        }
    } else if (goodSamples_ >= 6) {
        if (quality_.tier == VideoQualityState::Low) {
            quality_.tier = VideoQualityState::Mid;
            quality_.jpegQuality = cfg_.jpgQualityMid;
            quality_.scale = cfg_.scaleMid;
        } else if (quality_.tier == VideoQualityState::Mid) {
            quality_.tier = VideoQualityState::High;
            quality_.jpegQuality = cfg_.jpgQualityHigh;
            quality_.scale = cfg_.scaleHigh;
        }
    }
    quality_.width  = static_cast<int>(cfg_.camWidth  * quality_.scale);
    quality_.height = static_cast<int>(cfg_.camHeight * quality_.scale);
    if (quality_.tier != oldTier) {
        emit qualityChanged(static_cast<int>(quality_.tier), quality_.jpegQuality, quality_.width, quality_.height);
    }
}

void CameraService::runCapture() {
    const int w = cfg_.camWidth;
    const int h = cfg_.camHeight;
    const size_t frameSize = static_cast<size_t>(w) * h * 3 / 2;

    // На новых образах камера через libcamera (rpicam-vid / libcamera-vid),
    // на legacy-камерах Raspberry Pi 3 остаётся raspivid. Набор параметров
    // у них одинаковый.
    QString tool;
    for (const QString& candidate : {QString("rpicam-vid"), QString("libcamera-vid"),
                                      QString("raspivid")}) {
        const QString found = QStandardPaths::findExecutable(candidate);
        if (!found.isEmpty()) { tool = found; break; }
    }
    if (tool.isEmpty()) {
        emit error("No camera tool found (rpicam-vid / libcamera-vid / raspivid)");
        running_ = false;
        return;
    }

    QString cmd = QString("%1 --nopreview -t 0 --codec yuv420 -o - "
                          "--width %2 --height %3 --framerate %4 2>/dev/null")
                     .arg(tool).arg(w).arg(h).arg(cfg_.camFps);

    FILE* pipe = popen(cmd.toUtf8().constData(), "r");
    if (!pipe) {
        emit error("Cannot start " + tool);
        running_ = false;
        return;
    }

    QUdpSocket sock;
    QHostAddress dst;
    if (!clientHost_.isEmpty()) dst.setAddress(clientHost_);

    std::vector<uchar> raw(frameSize);

    // Запись на SD: свои кадры с фиксированным качеством и пониженной
    // частотой, чтобы файл не разрастался.
    const int recEvery = qMax(1, cfg_.camFps / qMax(1, cfg_.recordFps));
    int recTick = 0;
    const std::vector<int> recParams = {cv::IMWRITE_JPEG_QUALITY, cfg_.jpgQualityRecord};

    while (running_) {
        size_t got = fread(raw.data(), 1, frameSize, pipe);
        if (got != frameSize) {
            QThread::msleep(30);
            if (feof(pipe) || ferror(pipe)) break;
            continue;
        }

        // Камера отдаёт I420 (плоскости Y, U, V). В OpenCV константа
        // COLOR_YUV420p2BGR — это синоним YV12 (Y, V, U), из-за чего U и V
        // меняются местами и красная кожа уезжает в синий. Нужен именно I420.
        cv::Mat yuv(h + h / 2, w, CV_8UC1, raw.data());
        cv::Mat bgr;
        cv::cvtColor(yuv, bgr, cv::COLOR_YUV2BGR_I420);

        cv::Mat scaled;
        if (quality_.scale < 0.99) {
            cv::resize(bgr, scaled, cv::Size(quality_.width, quality_.height));
        } else {
            scaled = bgr;
        }

        std::vector<int> params = {cv::IMWRITE_JPEG_QUALITY, quality_.jpegQuality};
        std::vector<uchar> buf;
        cv::imencode(".jpg", scaled, buf, params);

        if (store_.enabled() && (++recTick % recEvery) == 0) {
            // Пишем полноразмерный кадр (bgr), а не потоковый scaled:
            // качество записи не должно зависеть от адаптивного стрима.
            std::vector<uchar> recBuf;
            cv::imencode(".jpg", bgr, recBuf, recParams);
            store_.append(reinterpret_cast<const char*>(recBuf.data()),
                          static_cast<int>(recBuf.size()));
        }

        if (!dst.isNull() && clientPort_ != 0 && buf.size() < 65000) {
            sock.writeDatagram(reinterpret_cast<const char*>(buf.data()), buf.size(), dst, clientPort_);
            framesSent_.fetch_add(1);
        }
        QThread::msleep(1000 / cfg_.camFps);
    }

    store_.setEnabled(false, cfg_.recordFps);
    pclose(pipe);
}

}
