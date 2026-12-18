#include "ui/MainWindow.h"
#include <QApplication>
#include <QCommandLineParser>

int main(int argc, char** argv) {
    QApplication app(argc, argv);
    app.setApplicationName("RobotCarDesktop");

    rc::MainWindow w;
    w.show();

    return app.exec();
}
