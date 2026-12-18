#include "core/RobotCore.h"
#include "comm/CommServer.h"
#include "camera/CameraService.h"
#include "Config.h"
#include <QCoreApplication>
#include <QTimer>
#include <QDebug>
#include <csignal>
#include <memory>

static std::unique_ptr<rc::RobotCore> g_core;

static void onSignal(int) {
    if (g_core) QMetaObject::invokeMethod(g_core.get(), []{ g_core.reset(); qApp->quit(); }, Qt::QueuedConnection);
}

int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    QString cfgPath = QString::fromUtf8(qgetenv("ROBOTCAR_CONFIG"));
    if (cfgPath.isEmpty()) cfgPath = "/etc/robotcar/config.json";
    if (app.arguments().size() > 1) cfgPath = app.arguments().at(1);

    rc::Config cfg = rc::Config::loadFromFile(cfgPath);
    g_core = std::make_unique<rc::RobotCore>(cfg);
    g_core->start();

    std::signal(SIGINT,  onSignal);
    std::signal(SIGTERM, onSignal);

    QTimer::singleShot(0, [core = g_core.get(), cfgPath]{
        core->logger().info("main", QString("Started, config=%1").arg(cfgPath));
    });

    return app.exec();
}
