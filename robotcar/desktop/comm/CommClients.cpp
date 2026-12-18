#include "CommClients.h"
#include <QJsonObject>
#include <QJsonDocument>
#include <QJsonArray>
#include <QHostAddress>
#include <QDateTime>
#include <QDebug>
#include <chrono>

namespace rc {

CommandClient::CommandClient(QObject* parent) : QObject(parent) {
    connect(&sock_, &QTcpSocket::connected, this, [this]{
        lastRxMs_ = QDateTime::currentMSecsSinceEpoch();
        emit connected();
        hbTimer_.start();
    });
    connect(&sock_, &QTcpSocket::disconnected, this, [this]{
        hbTimer_.stop();
        buf_.clear();
        emit disconnected();
    });
    connect(&sock_, &QTcpSocket::errorOccurred, this, [this](QAbstractSocket::SocketError){
        emit errorText(sock_.errorString());
    });
    connect(&sock_, &QTcpSocket::readyRead, this, &CommandClient::onReadyRead);

    // Heartbeat раз в 500 мс (подключаем таймер один раз, а не при каждом connect).
    hbTimer_.setInterval(500);
    connect(&hbTimer_, &QTimer::timeout, this, &CommandClient::sendHeartbeat);

    // Watchdog: если «подключены», но данные не приходят >4 с (типичный случай —
    // WiFi отвалился без FIN/RST), принудительно рвём сокет, чтобы UI ушёл в
    // переподключение, а не висел в zombie-состоянии.
    rxWatchdog_.setInterval(1000);
    connect(&rxWatchdog_, &QTimer::timeout, this, [this]{
        if (!isConnected()) return;
        qint64 now = QDateTime::currentMSecsSinceEpoch();
        if (now - lastRxMs_ > 4000) {
            qWarning() << "CommandClient: no data for 4s, forcing reconnect";
            sock_.abort();
        }
    });
    rxWatchdog_.start();
}

void CommandClient::connectToHost(const QString& host, uint16_t port) {
    // Если сокет застрял в ConnectingState/zombie — сначала сбрасываем его,
    // иначе повторный connectToHost молча игнорируется.
    if (sock_.state() != QAbstractSocket::UnconnectedState) sock_.abort();
    host_ = host; port_ = port;
    buf_.clear();
    sock_.connectToHost(host, port);
}

void CommandClient::disconnectFromHost() {
    hbTimer_.stop();
    buf_.clear();
    if (sock_.state() == QAbstractSocket::UnconnectedState) return;
    sock_.abort();   // мгновенный разрыв: закрывает сокет и эмитит disconnected
}

void CommandClient::sendCommand(const proto::Command& cmd) {
    if (!isConnected()) return;
    auto bytes = QString::fromStdString(proto::serializeCommand(cmd)).toLatin1();
    bytes.append('\n');
    sock_.write(bytes);
    sock_.flush();
}

void CommandClient::sendHeartbeat() {
    if (!isConnected()) return;
    proto::CmdHeartbeat hb{static_cast<uint64_t>(QDateTime::currentMSecsSinceEpoch())};
    sendCommand(hb);
}

void CommandClient::onReadyRead() {
    lastRxMs_ = QDateTime::currentMSecsSinceEpoch();
    buf_.append(sock_.readAll());
    int idx;
    while ((idx = buf_.indexOf('\n')) >= 0) {
        QByteArray line = buf_.left(idx).trimmed();
        buf_.remove(0, idx + 1);
        if (line.isEmpty()) continue;

        auto doc = QJsonDocument::fromJson(line);
        if (!doc.isObject()) continue;
        auto o = doc.object();
        QString type = o.value("type").toString();

        if (type == "event") {
            emit eventReceived(o.value("event").toString(), o);
        } else if (type == "log") {
            QString line = QString("[%1][%2][%3] %4")
                .arg(o.value("ts").toString())
                .arg(o.value("level").toInt())
                .arg(o.value("tag").toString())
                .arg(o.value("msg").toString());
            emit logReceived(line);
        } else if (type == "logdump") {
            QVector<QString> lines;
            for (const auto& v : o.value("lines").toArray()) lines.push_back(v.toString());
            emit logDumpReceived(lines);
        } else {
            proto::Telemetry t;
            if (proto::parseTelemetry(line.toStdString(), t)) emit telemetryReceived(t);
        }
    }
}

VideoClient::VideoClient(QObject* parent) : QObject(parent) {
    connect(&statsTimer_, &QTimer::timeout, this, [this]{
        int lossPct = total_ > 0 ? (lost_ * 100 / total_) : 0;
        emit metricsUpdated(0, lossPct, framesRecv_);
        if (rttReporter_) rttReporter_(0, lossPct);
        lost_ = 0; total_ = 0;
    });
    statsTimer_.setInterval(1000);
}

void VideoClient::bind(uint16_t port) {
    if (bound_) return;   // уже привязан — повторный bind не нужен
    if (!sock_.bind(QHostAddress::Any, port,
                    QUdpSocket::ShareAddress | QUdpSocket::ReuseAddressHint)) {
        qWarning() << "VideoClient: bind failed:" << sock_.errorString();
        return;
    }
    bound_ = true;
    connect(&sock_, &QUdpSocket::readyRead, this, &VideoClient::onDatagram);
    statsTimer_.start();
}

void VideoClient::onDatagram() {
    static const QByteArray SOI = QByteArray::fromHex("ffd8");
    static const QByteArray EOI = QByteArray::fromHex("ffd9");
    while (sock_.hasPendingDatagrams()) {
        qint64 sz = sock_.pendingDatagramSize();
        QByteArray buf(sz, 0);
        sock_.readDatagram(buf.data(), sz);

        int start = buf.indexOf(SOI);
        int end   = buf.indexOf(EOI);
        if (start < 0 || end < 0 || end < start) continue;
        QByteArray jpeg = buf.mid(start, end - start + 2);

        QImage img;
        if (img.loadFromData(jpeg, "JPEG")) {
            emit frameReady(img);
            ++framesRecv_;
            ++total_;
        }
    }
}

}
