#pragma once

#include "../../common/Protocol.h"
#include "../../common/Types.h"
#include "../Config.h"
#include "../core/Logger.h"
#include <QObject>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>
#include <QSet>
#include <atomic>

namespace rc {

class RobotCore;

class CommServer : public QObject {
    Q_OBJECT
public:
    CommServer(const Config& cfg, Logger* logger, QObject* parent = nullptr);

    void start();
    void broadcastTelemetry(const proto::Telemetry& t);
    void broadcastEvent(const QString& eventName, const QJsonObject& extra = {});
    void setCommandHandler(std::function<void(const proto::Command&)> h) { handler_ = h; }
    bool hasClient() const { return !clients_.isEmpty(); }
    void sendLogDump(const QVector<QString>& lines);

signals:
    void clientConnected(const QString& addr);
    void clientDisconnected();
    void linkLost();
    void linkRestored();

private:
    void onNewConn();
    void onReadyRead();
    void checkHeartbeat();

    Config cfg_;
    Logger* logger_;
    QTcpServer ctrlServer_;
    QSet<QTcpSocket*> clients_;
    std::function<void(const proto::Command&)> handler_;
    QTimer hbTimer_;
    std::atomic_int64_t lastHbMs_{0};
    std::atomic_bool linkAlive_{false};
    bool declaredLost_{false};   // была объявлена потеря по heartbeat
};

}
