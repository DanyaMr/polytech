#pragma once

#include "../../common/Protocol.h"
#include "../../common/Types.h"
#include <QObject>
#include <QTcpSocket>
#include <QTimer>
#include <QUdpSocket>
#include <QImage>
#include <functional>

namespace rc {

class CommandClient : public QObject {
    Q_OBJECT
public:
    explicit CommandClient(QObject* parent = nullptr);

    void connectToHost(const QString& host, uint16_t port);
    void disconnectFromHost();
    void sendCommand(const proto::Command& cmd);
    void sendHeartbeat();
    bool isConnected() const { return sock_.state() == QAbstractSocket::ConnectedState; }
    bool isActive() const { return sock_.state() != QAbstractSocket::UnconnectedState; }
    QString errorString() const { return sock_.errorString(); }

signals:
    void connected();
    void disconnected();
    void errorText(const QString& msg);
    void eventReceived(const QString& eventName, const QJsonObject& data);
    void logReceived(const QString& line);
    void logDumpReceived(const QVector<QString>& lines);
    void telemetryReceived(const proto::Telemetry& t);

private:
    void onReadyRead();

    QTcpSocket sock_;
    QString host_;
    uint16_t port_{0};
    QTimer hbTimer_;
    QTimer rxWatchdog_;
    qint64 lastRxMs_{0};
    QByteArray buf_;
};

class VideoClient : public QObject {
    Q_OBJECT
public:
    explicit VideoClient(QObject* parent = nullptr);

    void bind(uint16_t port);
    void setRttReporter(std::function<void(int,int)> r) { rttReporter_ = r; }

signals:
    void frameReady(const QImage& img);
    void metricsUpdated(int rttMs, int lossPct, uint32_t framesRecv);

private:
    void onDatagram();

    QUdpSocket sock_;
    bool bound_{false};
    QByteArray accum_;
    uint32_t framesRecv_{0};
    std::function<void(int,int)> rttReporter_;
    QTimer statsTimer_;
    int lastSeqRecv_{-1};
    int lost_{0};
    int total_{0};
};

class TelemetryClient : public QObject {
    Q_OBJECT
public:
    explicit TelemetryClient(QObject* parent = nullptr) : QObject(parent) {}

signals:
    void telemetryReceived(const proto::Telemetry& t);
};

}
