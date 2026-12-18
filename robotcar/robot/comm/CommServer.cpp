#include "CommServer.h"
#include <QHostAddress>
#include <QNetworkInterface>
#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QDebug>

namespace rc {

CommServer::CommServer(const Config& cfg, Logger* logger, QObject* parent)
    : QObject(parent), cfg_(cfg), logger_(logger) {
    connect(&ctrlServer_, &QTcpServer::newConnection, this, &CommServer::onNewConn);
    connect(&hbTimer_, &QTimer::timeout, this, &CommServer::checkHeartbeat);
    hbTimer_.setInterval(cfg_.hbIntervalMs);
}

void CommServer::start() {
    if (!ctrlServer_.listen(QHostAddress::Any, cfg_.ctrlPort)) {
        logger_->error("comm", QString("Cannot listen on %1: %2")
                       .arg(cfg_.ctrlPort).arg(ctrlServer_.errorString()));
        return;
    }
    hbTimer_.start();
    logger_->info("comm", QString("Listening on TCP %1").arg(cfg_.ctrlPort));
}

void CommServer::onNewConn() {
    while (ctrlServer_.hasPendingConnections()) {
        auto* s = ctrlServer_.nextPendingConnection();
        clients_.insert(s);
        connect(s, &QTcpSocket::readyRead, this, [this, s]{ onReadyRead(); });
        connect(s, &QTcpSocket::disconnected, this, [this, s]{
            // Причина важна: RemoteHostClosed (клиент ушёл) vs NetworkError (WiFi).
            logger_->warn("comm", QString("Client disconnected: %1 (%2)")
                              .arg(s->peerAddress().toString(), s->errorString()));
            clients_.remove(s);
            s->deleteLater();
            if (clients_.isEmpty()) {
                linkAlive_ = false;
                emit clientDisconnected();
            }
        });
        emit clientConnected(s->peerAddress().toString());
        logger_->info("comm", "Client connected: " + s->peerAddress().toString());
    }
}

void CommServer::onReadyRead() {
    auto* s = qobject_cast<QTcpSocket*>(sender());
    if (!s) return;
    while (s->canReadLine()) {
        QByteArray line = s->readLine().trimmed();
        if (line.isEmpty()) continue;
        proto::Command cmd;
        if (proto::parseCommand(line.toStdString(), cmd)) {
            if (std::holds_alternative<proto::CmdHeartbeat>(cmd)) {
                lastHbMs_ = QDateTime::currentMSecsSinceEpoch();
                if (!linkAlive_.exchange(true)) {
                    if (declaredLost_) {          // heartbeat раньше пропадал
                        declaredLost_ = false;
                        logger_->info("comm", "Heartbeat restored");
                        emit linkRestored();
                    }
                }
            } else if (std::holds_alternative<proto::CmdRequestLogs>(cmd)) {
                logger_->info("comm", "Client requested log dump");
                sendLogDump(logger_->dumpAll());
            } else if (std::holds_alternative<proto::CmdRecFetch>(cmd)) {
                // Скачивание записи = тысячи запросов, в лог не пишем.
                if (handler_) handler_(cmd);
            } else {
                logger_->debug("comm", "Command received: " + line);
                if (handler_) handler_(cmd);
            }
        } else {
            logger_->warn("comm", "Bad command: " + line);
        }
    }
}

void CommServer::checkHeartbeat() {
    if (clients_.isEmpty()) return;
    qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (linkAlive_ && (now - lastHbMs_.load()) > cfg_.hbTimeoutMs) {
        linkAlive_ = false;
        declaredLost_ = true;
        logger_->warn("comm", "Heartbeat lost, declaring link lost");
        emit linkLost();
    }
}

void CommServer::broadcastTelemetry(const proto::Telemetry& t) {
    auto json = QString::fromStdString(proto::serializeTelemetry(t)).toLatin1();
    json.append('\n');
    for (auto* s : clients_) {
        if (s->state() == QAbstractSocket::ConnectedState) s->write(json);
    }
}

void CommServer::broadcastEvent(const QString& eventName, const QJsonObject& extra) {
    QJsonObject o = extra;
    o["type"] = "event";
    o["event"] = eventName;
    o["ts"] = QString::number(QDateTime::currentMSecsSinceEpoch());
    auto json = QJsonDocument(o).toJson(QJsonDocument::Compact).append('\n');
    for (auto* s : clients_) {
        if (s->state() == QAbstractSocket::ConnectedState) s->write(json);
    }
}

void CommServer::sendLogDump(const QVector<QString>& lines) {
    QJsonObject o;
    o["type"] = "logdump";
    o["count"] = lines.size();
    QJsonArray arr;
    for (const auto& l : lines) arr.append(l);
    o["lines"] = arr;
    auto json = QJsonDocument(o).toJson(QJsonDocument::Compact).append('\n');
    for (auto* s : clients_) {
        if (s->state() == QAbstractSocket::ConnectedState) s->write(json);
    }
}

}
