#include "MainWindow.h"
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QGridLayout>
#include <QComboBox>
#include <QKeyEvent>
#include <QStatusBar>
#include <QPixmap>
#include <QImage>
#include <QGroupBox>
#include <QFrame>
#include <QDebug>
#include <QApplication>
#include <QAbstractSpinBox>

namespace rc {

MainWindow::MainWindow(QWidget* parent) : QMainWindow(parent) {
    setWindowTitle("Robot Car Control");
    resize(1240, 760);
    setMinimumSize(980, 560);

    tabs_ = new QTabWidget(this);
    setCentralWidget(tabs_);

    buildStatusBar();
    buildControlTab();
    buildBatchTab();
    buildRecordingTab();
    buildLogTab();
    connectAll();

    qApp->installEventFilter(this);
    setFocus(Qt::OtherFocusReason);

    keepAlive_ = new QTimer(this);
    keepAlive_->setInterval(150);
    connect(keepAlive_, &QTimer::timeout, this, &MainWindow::sendHeldMove);

    // Авто-переподключение: если связь оборвалась (WiFi/робот перезагрузился),
    // повторяем попытку каждые 2 с, пока пользователь не нажмёт «Connect» ещё раз.
    reconnectTimer_ = new QTimer(this);
    reconnectTimer_->setInterval(2000);
    connect(reconnectTimer_, &QTimer::timeout, this, [this]{
        if (!wantConnected_ || cmd_.isConnected() || cmd_.isActive()) return;
        cmd_.connectToHost(hostEdit_->text(), proto::DEFAULT_CTRL_PORT);
    });
}

MainWindow::~MainWindow() {
    if (qApp) qApp->removeEventFilter(this);
}

bool MainWindow::isTextInput(const QWidget* w) {
    // QAbstractSpinBox намеренно не считается текстовым полем: в нём
    // латинские W/A/S/D не вводятся (там только цифры), поэтому движение
    // должно работать, даже пока поле держит фокус после подстройки.
    if (qobject_cast<const QLineEdit*>(w)) return true;
    if (qobject_cast<const QPlainTextEdit*>(w)) return true;
    return false;
}

bool MainWindow::eventFilter(QObject* obj, QEvent* ev) {
    switch (ev->type()) {
        case QEvent::KeyPress:
        case QEvent::KeyRelease: {
            auto* ke = static_cast<QKeyEvent*>(ev);
            QWidget* fw = QApplication::focusWidget();
            if (ke->modifiers().testFlag(Qt::ControlModifier)
                || ke->modifiers().testFlag(Qt::MetaModifier)
                || ke->modifiers().testFlag(Qt::AltModifier)) {
                break;
            }
            if (isTextInput(fw)) break;
            if (handleControlKey(ke->key(), ev->type() == QEvent::KeyPress, ke->isAutoRepeat())) {
                // Движение заработало — возвращаем фокус окну, иначе следующие
                // нажатия W/A/S/D продолжат уходить в спинбокс.
                if (ev->type() == QEvent::KeyPress && fw
                    && qobject_cast<const QAbstractSpinBox*>(fw)) {
                    fw->clearFocus();
                    setFocus(Qt::OtherFocusReason);
                }
                return true;
            }
            break;
        }
        case QEvent::ApplicationDeactivate:
        case QEvent::WindowDeactivate:
            releaseAllKeys();
            break;
        case QEvent::WindowActivate:
        case QEvent::ApplicationActivate: {
            // После возврата в окно (Cmd+Tab, переключение на другое приложение)
            // фокус часто остаётся в hostEdit_ или нигде — тогда WASD не работает.
            // Снимаем фокус с hostEdit_ и ставим на главное окно.
            QWidget* fw = QApplication::focusWidget();
            if (!fw || fw == hostEdit_) {
                if (fw == hostEdit_) fw->clearFocus();
                setFocus(Qt::ActiveWindowFocusReason);
            }
            break;
        }
        default:
            break;
    }
    return QMainWindow::eventFilter(obj, ev);
}

void MainWindow::keyPressEvent(QKeyEvent* ev) {
    // Резервный путь: событие доходит прямо до MainWindow, минуя eventFilter
    // (обычно когда фокус на виджете, который игнорирует клавишу и Qt
    // пробрасывает её вверх по цепочке).
    QWidget* fw = QApplication::focusWidget();
    if (ev->modifiers().testFlag(Qt::ControlModifier)
        || ev->modifiers().testFlag(Qt::MetaModifier)
        || ev->modifiers().testFlag(Qt::AltModifier)) {
        QMainWindow::keyPressEvent(ev);
        return;
    }
    if (isTextInput(fw)) {
        QMainWindow::keyPressEvent(ev);
        return;
    }
    if (handleControlKey(ev->key(), true, ev->isAutoRepeat())) {
        if (fw && qobject_cast<const QAbstractSpinBox*>(fw)) {
            fw->clearFocus();
            setFocus(Qt::OtherFocusReason);
        }
        ev->accept();
        return;
    }
    QMainWindow::keyPressEvent(ev);
}

void MainWindow::keyReleaseEvent(QKeyEvent* ev) {
    QWidget* fw = QApplication::focusWidget();
    if (ev->modifiers().testFlag(Qt::ControlModifier)
        || ev->modifiers().testFlag(Qt::MetaModifier)
        || ev->modifiers().testFlag(Qt::AltModifier)) {
        QMainWindow::keyReleaseEvent(ev);
        return;
    }
    if (isTextInput(fw)) {
        QMainWindow::keyReleaseEvent(ev);
        return;
    }
    if (handleControlKey(ev->key(), false, ev->isAutoRepeat())) {
        ev->accept();
        return;
    }
    QMainWindow::keyReleaseEvent(ev);
}

void MainWindow::releaseAllKeys() {
    keysHeld_.clear();
    if (heldDir_ != MoveDirection::Stop) {
        heldDir_ = MoveDirection::Stop;
        cmd_.sendCommand(proto::CmdMove{MoveDirection::Stop, 0});
        keepAlive_->stop();
    }
}

void MainWindow::sendHeldMove() {
    if (heldDir_ != MoveDirection::Stop) cmd_.sendCommand(proto::CmdMove{heldDir_, speed_});
}

void MainWindow::buildControlTab() {
    controlTab_ = new QWidget;
    auto* root = new QHBoxLayout(controlTab_);

    // --- Левая часть: видео (большая область) ---
    auto* videoBox = new QGroupBox("Видео с робота");
    auto* vl = new QVBoxLayout(videoBox);
    videoView_ = new QLabel;
    videoView_->setAlignment(Qt::AlignCenter);
    videoView_->setMinimumSize(320, 240);
    videoView_->setStyleSheet("background:black;color:#555;font-size:14px;");
    videoView_->setText("Нет видеопотока\nПодключитесь к роботу");
    qualityLabel_ = new QLabel("Quality: ---");
    vl->addWidget(videoView_, 1);
    vl->addWidget(qualityLabel_);

    // --- Левая часть снизу: камера и LED (вынесено из правой колонки,
    //     чтобы кнопки WASD и режима не сжимались по высоте) ---
    auto* leftCol = new QVBoxLayout;
    leftCol->setSpacing(6);

    // --- Правая часть: управление + статус ---
    auto* rightCol = new QVBoxLayout;
    rightCol->setSpacing(6);

    auto* moveBox = new QGroupBox("Движение (WASD)");
    auto* gl = new QGridLayout(moveBox);
    btnFwd_  = new QPushButton("▲ Forward (W)");
    btnBack_ = new QPushButton("▼ Back (S)");
    btnLeft_ = new QPushButton("◄ Left (A)");
    btnRight_= new QPushButton("► Right (D)");
    btnStop_ = new QPushButton("■ Stop");
    btnEStop_= new QPushButton("⚡ EMERGENCY STOP");
    btnEStop_->setStyleSheet("background:#c00;color:white;font-weight:bold;padding:8px;");
    btnEStop_->setToolTip(
        "Аварийная остановка.\n"
        "Повторное нажатие сбрасывает аварийный режим (робот переходит в Idle).");
    btnUnlock_ = new QPushButton("🔓 Разблокировать");
    btnUnlock_->setMinimumHeight(28);
    btnUnlock_->setToolTip(
        "Робот не едет, если датчик видит препятствие близко.\n"
        "Нажмите, чтобы разрешить движение у стены (и обратно — заблокировать).");
    updateUnlockButton();
    btnThereBack_ = new QPushButton("↩ Туда и обратно");
    btnThereBack_->setMinimumHeight(28);
    btnThereBack_->setToolTip(
        "Ехать вперёд до стены, развернуться на 180°\n"
        "и вернуться в исходную точку (после разворота — снова вперёд).");

    for (auto* b : {btnFwd_, btnBack_, btnLeft_, btnRight_})
        b->setMinimumHeight(30);
    btnStop_->setMinimumHeight(28);
    btnEStop_->setMinimumHeight(28);

    btnReset_ = new QPushButton("⟲ Сброс (Idle)");
    btnReset_->setMinimumHeight(28);
    btnReset_->setToolTip(
        "Вернуть робота в режим Idle и снять аварийную остановку.\n"
        "После E-STOP (Пробел) робот не едет, пока не нажата эта кнопка.");

    for (auto* b : {btnFwd_, btnBack_, btnLeft_, btnRight_, btnStop_, btnEStop_,
                    btnUnlock_, btnThereBack_, btnReset_})
        b->setFocusPolicy(Qt::NoFocus);

    gl->addWidget(btnFwd_,   0, 1);
    gl->addWidget(btnLeft_,  1, 0);
    gl->addWidget(btnStop_,  1, 1);
    gl->addWidget(btnRight_, 1, 2);
    gl->addWidget(btnBack_,  2, 1);
    gl->addWidget(btnUnlock_, 3, 0, 1, 3);
    gl->addWidget(btnEStop_, 4, 0, 1, 3);
    gl->addWidget(btnReset_, 5, 0, 1, 3);
    gl->addWidget(btnThereBack_, 6, 0, 1, 3);

    auto* speedBox = new QGroupBox("Скорость");
    auto* sl = new QGridLayout(speedBox);
    speedSlider_ = new QSlider(Qt::Horizontal);
    speedSlider_->setRange(10, 100);
    speedSlider_->setValue(speed_);
    speedSlider_->setFocusPolicy(Qt::NoFocus);
    speedSpin_ = new QSpinBox;
    speedSpin_->setRange(10, 100);
    speedSpin_->setValue(speed_);
    speedSpin_->setSuffix(" %");
    speedSpin_->setFocusPolicy(Qt::StrongFocus);
    sl->addWidget(speedSlider_, 0, 0);
    sl->addWidget(speedSpin_, 0, 1);
    connect(speedSlider_, &QSlider::valueChanged, this, &MainWindow::onSpeedChanged);
    connect(speedSpin_, &QSpinBox::valueChanged, this, &MainWindow::onSpeedChanged);

    auto* turnBox = new QGroupBox("Поворот 90°");
    auto* tl = new QGridLayout(turnBox);

    auto mk = [](int val) {
        auto* w = new QWidget;
        auto* h = new QHBoxLayout(w);
        h->setContentsMargins(0, 0, 0, 0);
        h->setSpacing(4);
        auto* minus = new QPushButton("−");
        auto* plus  = new QPushButton("+");
        auto* b = new QSpinBox;
        b->setRange(50, 2500);
        b->setValue(val);
        b->setSingleStep(50);
        b->setSuffix(" ms");
        b->setFocusPolicy(Qt::StrongFocus);
        for (auto* x : {minus, plus}) {
            x->setFixedWidth(30);
            x->setFocusPolicy(Qt::NoFocus);
        }
        QObject::connect(minus, &QPushButton::clicked, b, [b]{ b->setValue(b->value() - 50); });
        QObject::connect(plus,  &QPushButton::clicked, b, [b]{ b->setValue(b->value() + 50); });
        h->addWidget(minus);
        h->addWidget(b, 1);
        h->addWidget(plus);
        return std::make_tuple(w, b);
    };

    auto [lw, turnLeftSpin] = mk(1000);
    auto [rw, turnRightSpin] = mk(1150);
    turnLeftSpin_  = turnLeftSpin;
    turnRightSpin_ = turnRightSpin;

    tl->addWidget(new QLabel("Влево:"), 0, 0);
    tl->addWidget(lw, 0, 1);
    tl->addWidget(new QLabel("Вправо:"), 1, 0);
    tl->addWidget(rw, 1, 1);

    btnTurnTuneLeft_  = new QPushButton("◀ Тест влево");
    btnTurnTuneRight_ = new QPushButton("Тест вправо ▶");
    btnTurnTuneLeft_->setFocusPolicy(Qt::NoFocus);
    btnTurnTuneRight_->setFocusPolicy(Qt::NoFocus);
    tl->addWidget(btnTurnTuneLeft_,  2, 0);
    tl->addWidget(btnTurnTuneRight_, 2, 1);

    connect(turnLeftSpin_,    &QSpinBox::valueChanged, this, &MainWindow::onTurnTimeChanged);
    connect(turnRightSpin_,   &QSpinBox::valueChanged, this, &MainWindow::onTurnTimeChanged);
    connect(btnTurnTuneLeft_,  &QPushButton::clicked, this, [this] { tuneTurn(true); });
    connect(btnTurnTuneRight_, &QPushButton::clicked, this, [this] { tuneTurn(false); });

    auto* trimBox = new QGroupBox("Выравнивание");
    trimBox->setToolTip(
        "Компенсация разницы скоростей сторон.\n"
        "«Вперёд» — настройка для езды вперёд, «Назад» — отдельно для заднего хода.\n"
        "Если уводит ВЛЕВО — увеличивайте значение,\n"
        "если уводит ВПРАВО — уменьшайте.\n"
        "Подбирайте по 1-2%, робот должен идти по прямой.");
    auto* trl = new QGridLayout(trimBox);

    trimSlider_ = new QSlider(Qt::Horizontal);
    trimSlider_->setRange(-30, 30);
    trimSlider_->setValue(0);
    trimSlider_->setFocusPolicy(Qt::NoFocus);
    trimSpin_ = new QSpinBox;
    trimSpin_->setRange(-30, 30);
    trimSpin_->setValue(0);
    trimSpin_->setSingleStep(1);
    trimSpin_->setSuffix(" %");
    trimSpin_->setFocusPolicy(Qt::StrongFocus);

    trimBackSlider_ = new QSlider(Qt::Horizontal);
    trimBackSlider_->setRange(-30, 30);
    trimBackSlider_->setValue(0);
    trimBackSlider_->setFocusPolicy(Qt::NoFocus);
    trimBackSpin_ = new QSpinBox;
    trimBackSpin_->setRange(-30, 30);
    trimBackSpin_->setValue(0);
    trimBackSpin_->setSingleStep(1);
    trimBackSpin_->setSuffix(" %");
    trimBackSpin_->setFocusPolicy(Qt::StrongFocus);

    trimValueLabel_ = new QLabel;
    trimBackValueLabel_ = new QLabel;
    for (auto* l : {trimValueLabel_, trimBackValueLabel_}) {
        l->setStyleSheet("color:#888;font-size:11px;");
    }

    trl->addWidget(new QLabel("Вперёд"), 0, 0);
    trl->addWidget(trimSlider_, 0, 1);
    trl->addWidget(trimSpin_,   0, 2);
    trl->addWidget(trimValueLabel_, 1, 0, 1, 3);
    trl->addWidget(new QLabel("Назад"),  2, 0);
    trl->addWidget(trimBackSlider_, 2, 1);
    trl->addWidget(trimBackSpin_,   2, 2);
    trl->addWidget(trimBackValueLabel_, 3, 0, 1, 3);
    connect(trimSlider_, &QSlider::valueChanged, this, &MainWindow::onTrimChanged);
    connect(trimSpin_,   &QSpinBox::valueChanged, this, &MainWindow::onTrimChanged);
    connect(trimBackSlider_, &QSlider::valueChanged, this, &MainWindow::onTrimBackChanged);
    connect(trimBackSpin_,   &QSpinBox::valueChanged, this, &MainWindow::onTrimBackChanged);
    updateTrimLabels();

    auto* keysHint = new QLabel(
        "W/S — вперёд-назад, A/D — влево-вправо\n"
        "Стрелки — камера, +/- — скорость\n"
        "Пробел — аварийный стоп (повторно — сброс)");
    keysHint->setStyleSheet("color:#888;font-size:11px;");
    keysHint->setAlignment(Qt::AlignCenter);
    gl->addWidget(keysHint, 7, 0, 1, 3);
    auto* infoBox = new QGroupBox("Статус");
    auto* il = new QHBoxLayout(infoBox);
    il->setContentsMargins(8, 4, 8, 4);
    il->setSpacing(10);
    statusLabel_= new QLabel("Статус: Idle");
    statusLabel_->setStyleSheet("font-size:11px;color:#ccc;");
    il->addWidget(statusLabel_, 1);

    auto* ledBox = new QGroupBox("Диод TM1637");
    auto* ll = new QHBoxLayout(ledBox);
    ll->setContentsMargins(8, 4, 8, 4);
    ll->setSpacing(6);
    auto* ledCombo_ = new QComboBox;
    ledCombo_->setFocusPolicy(Qt::NoFocus);
    ledCombo_->addItem("Off", 0);
    ledCombo_->addItem("Heart", 1);
    ledCombo_->addItem("Check", 2);
    ledCombo_->addItem("Diag", 3);
    ledCombo_->addItem("Border", 4);
    ledCombo_->addItem("Smile", 5);
    ledCombo_->addItem("Stop", 6);
    ledCombo_->addItem("All On", 99);
    ledCombo_->setCurrentIndex(0);
    ledCombo_->setToolTip("Выберите, чем светить диод, и примените");
    auto* btnLedApply_ = new QPushButton("Применить");
    btnLedApply_->setFocusPolicy(Qt::NoFocus);
    ll->addWidget(new QLabel("Паттерн:"));
    ll->addWidget(ledCombo_, 1);
    ll->addWidget(btnLedApply_);
    connect(btnLedApply_, &QPushButton::clicked, this, [this, ledCombo_]{
        ledPattern_ = ledCombo_->currentData().toInt();
        cmd_.sendCommand(proto::CmdLed{ledPattern_});
    });

    leftCol->addWidget(ledBox);

    rightCol->addWidget(connectBox_);
    rightCol->addWidget(moveBox);
    rightCol->addWidget(speedBox);
    rightCol->addWidget(turnBox);
    rightCol->addWidget(trimBox);
    rightCol->addWidget(infoBox);
    rightCol->addStretch();

    auto* leftWrap = new QVBoxLayout;
    leftWrap->setSpacing(6);
    leftWrap->addWidget(videoBox, 1);
    leftWrap->addLayout(leftCol);

    root->addLayout(leftWrap, 3);
    root->addLayout(rightCol, 2);

    tabs_->addTab(controlTab_, "Control");
}

void MainWindow::buildBatchTab() {
    batchView_ = new BatchTab;
    tabs_->addTab(batchView_, "Сценарий");
    connect(batchView_, &BatchTab::runRequested, this,
            [this](const std::vector<proto::BatchStep>& steps){
                cmd_.sendCommand(proto::CmdBatchRun{steps});
            });
    connect(batchView_, &BatchTab::stopRequested, this, [this]{
        cmd_.sendCommand(proto::CmdSetMode{RobotMode::Idle});
    });
}

void MainWindow::buildRecordingTab() {
    recordingView_ = new RecordingTab;
    tabs_->addTab(recordingView_, "Запись");
    connect(recordingView_, &RecordingTab::listRequested, this, [this]{
        cmd_.sendCommand(proto::CmdRecList{});
    });
    connect(recordingView_, &RecordingTab::chunkRequested, this,
            [this](const QString& name, qint64 off, int len){
                cmd_.sendCommand(proto::CmdRecFetch{name.toStdString(), off, len});
            });
    connect(recordingView_, &RecordingTab::deleteRequested, this,
            [this](const QString& name, bool all){
                cmd_.sendCommand(proto::CmdRecDelete{name.toStdString(), all});
            });
}

void MainWindow::buildLogTab() {
    logTab_ = new QWidget;
    auto* l = new QVBoxLayout(logTab_);
    logView_ = new QPlainTextEdit;
    logView_->setReadOnly(true);
    logView_->setMaximumBlockCount(5000);
    l->addWidget(logView_);
    tabs_->addTab(logTab_, "Logs");
}

void MainWindow::buildStatusBar() {
    connectBox_ = new QGroupBox("Подключение");
    auto* cl2 = new QHBoxLayout(connectBox_);
    cl2->setContentsMargins(6, 4, 6, 4);
    hostEdit_ = new QLineEdit("172.20.10.14");
    hostEdit_->setFocusPolicy(Qt::ClickFocus);
    hostEdit_->setMinimumWidth(120);
    connectBtn_ = new QPushButton("Connect");
    connectBtn_->setFocusPolicy(Qt::NoFocus);
    cl2->addWidget(new QLabel("Host:"));
    cl2->addWidget(hostEdit_, 1);
    cl2->addWidget(connectBtn_);
}

void MainWindow::connectAll() {
    connect(connectBtn_, &QPushButton::clicked, this, &MainWindow::doConnect);
    connect(btnFwd_,   &QPushButton::pressed,  this, [this]{ sendMove(MoveDirection::Forward); });
    connect(btnBack_,  &QPushButton::pressed,  this, [this]{ sendMove(MoveDirection::Backward); });
    connect(btnLeft_,  &QPushButton::pressed,  this, [this]{ sendMove(MoveDirection::Left); });
    connect(btnRight_, &QPushButton::pressed,  this, [this]{ sendMove(MoveDirection::Right); });
    connect(btnFwd_,   &QPushButton::released, this, [this]{ sendMove(MoveDirection::Stop); });
    connect(btnBack_,  &QPushButton::released, this, [this]{ sendMove(MoveDirection::Stop); });
    connect(btnLeft_,  &QPushButton::released, this, [this]{ sendMove(MoveDirection::Stop); });
    connect(btnRight_, &QPushButton::released, this, [this]{ sendMove(MoveDirection::Stop); });
    connect(btnStop_,  &QPushButton::clicked,  this, [this]{ sendMove(MoveDirection::Stop); });
    connect(btnEStop_, &QPushButton::clicked, this, [this]{ toggleEmergency(); });
    connect(btnReset_, &QPushButton::clicked, this, [this]{
        cmd_.sendCommand(proto::CmdSetMode{RobotMode::Idle});
        statusLabel_->setText("Статус: сброс -> Idle");
    });
    connect(btnUnlock_, &QPushButton::clicked, this, &MainWindow::toggleUnlock);
    connect(btnThereBack_, &QPushButton::clicked, this, [this]{ cmd_.sendCommand(proto::CmdThereAndBack{}); });

    connect(&cmd_, &CommandClient::connected,    this, &MainWindow::onConnected);
    connect(&cmd_, &CommandClient::disconnected, this, &MainWindow::onDisconnected);
    connect(&cmd_, &CommandClient::errorText, this, [this](const QString& msg){
        // Причина обрыва — в лог, чтобы можно было понять, что случилось.
        logView_->appendPlainText(QString("[client] %1").arg(msg));
    });
    connect(&cmd_, &CommandClient::telemetryReceived, this, &MainWindow::onTelemetry);
    connect(&cmd_, &CommandClient::eventReceived, this, &MainWindow::onEvent);
    connect(&cmd_, &CommandClient::logReceived,   this, &MainWindow::onLogLine);
    connect(&cmd_, &CommandClient::logDumpReceived,this, &MainWindow::onLogDump);
    connect(&cmd_, &CommandClient::eventReceived, recordingView_, &RecordingTab::onEvent);
    connect(&cmd_, &CommandClient::eventReceived, batchView_, &BatchTab::onEvent);
    connect(&video_, &VideoClient::frameReady,    this, &MainWindow::onFrame);
    connect(&video_, &VideoClient::metricsUpdated,this, [this](int rtt, int loss, uint32_t f){
        qualityLabel_->setText(QString("RTT≈%1ms Loss=%2% Frames=%3").arg(rtt).arg(loss).arg(f));
        cmd_.sendCommand(proto::CmdNetMetrics{rtt, loss});
    });
}

void MainWindow::doConnect() {
    if (wantConnected_) {
        // Повторное нажатие — отключиться и прекратить авто-переподключение.
        wantConnected_ = false;
        reconnectTimer_->stop();
        releaseAllKeys();
        cmd_.disconnectFromHost();
        keepAlive_->stop();
        statusLabel_->setText("Статус: отключено");
        return;
    }
    wantConnected_ = true;
    QString host = hostEdit_->text();
    statusLabel_->setText("Статус: подключаюсь…");
    cmd_.connectToHost(host, proto::DEFAULT_CTRL_PORT);
    video_.bind(proto::DEFAULT_VIDEO_PORT);
    reconnectTimer_->start();
    hostEdit_->clearFocus();
    this->setFocus(Qt::OtherFocusReason);
}

static int trimSidePct(int base, int value, int sign) {
    int p = base * (100 + sign * value) / 100;
    if (p > 100) p = 100;
    if (p < 0)   p = 0;
    return p;
}

void MainWindow::onTrimChanged(int value) {
    if (value < -30) value = -30;
    if (value > 30)  value = 30;
    if (trimSlider_ && trimSlider_->value() != value) {
        QSignalBlocker b1(trimSlider_);
        trimSlider_->setValue(value);
    }
    if (trimSpin_ && trimSpin_->value() != value) {
        QSignalBlocker b2(trimSpin_);
        trimSpin_->setValue(value);
    }
    updateTrimLabels();
    sendTrim();
}

void MainWindow::onTrimBackChanged(int value) {
    if (value < -30) value = -30;
    if (value > 30)  value = 30;
    if (trimBackSlider_ && trimBackSlider_->value() != value) {
        QSignalBlocker b1(trimBackSlider_);
        trimBackSlider_->setValue(value);
    }
    if (trimBackSpin_ && trimBackSpin_->value() != value) {
        QSignalBlocker b2(trimBackSpin_);
        trimBackSpin_->setValue(value);
    }
    updateTrimLabels();
    sendTrim();
}

void MainWindow::updateTrimLabels() {
    int base = speed_ ? speed_ : 27;
    if (trimValueLabel_) {
        int v = trimSpin_ ? trimSpin_->value() : 0;
        trimValueLabel_->setText(
            QString("Вперёд %1% → левая %2% | правая %3%")
                .arg(v).arg(trimSidePct(base, v, +1)).arg(trimSidePct(base, v, -1)));
    }
    if (trimBackValueLabel_) {
        int v = trimBackSpin_ ? trimBackSpin_->value() : 0;
        trimBackValueLabel_->setText(
            QString("Назад %1% → левая %2% | правая %3%")
                .arg(v).arg(trimSidePct(base, v, +1)).arg(trimSidePct(base, v, -1)));
    }
}

void MainWindow::sendTrim() {
    int f = trimSpin_ ? trimSpin_->value() : 0;
    int b = trimBackSpin_ ? trimBackSpin_->value() : 0;
    cmd_.sendCommand(proto::CmdSetTrim{f, b});
}

void MainWindow::toggleUnlock() {
    manualUnlocked_ = !manualUnlocked_;
    updateUnlockButton();
    cmd_.sendCommand(proto::CmdSetManualUnlock{manualUnlocked_});
}

void MainWindow::updateUnlockButton() {
    if (!btnUnlock_) return;
    btnUnlock_->setText(manualUnlocked_ ? "🔒 Заблокировать" : "🔓 Разблокировать");
    btnUnlock_->setStyleSheet(manualUnlocked_
        ? "background:#f80;color:white;font-weight:bold;padding:6px;"
        : "background:#444;color:#ddd;padding:6px;");
}

void MainWindow::onTurnTimeChanged() {
    int l = turnLeftSpin_  ? turnLeftSpin_->value()  : 1000;
    int r = turnRightSpin_ ? turnRightSpin_->value() : 1150;
    if (turnValueLabel_) {
        turnValueLabel_->setText(QString("Поворот 90°: влево %1 ms, вправо %2 ms").arg(l).arg(r));
    }
    sendTurnTime();
    updateTrimLabels();
}

void MainWindow::sendTurnTime() {
    int l = turnLeftSpin_  ? turnLeftSpin_->value()  : 1000;
    int r = turnRightSpin_ ? turnRightSpin_->value() : 1150;
    cmd_.sendCommand(proto::CmdSetTurnTime{static_cast<uint16_t>(l), static_cast<uint16_t>(r)});
}

void MainWindow::tuneTurn(bool left) {
    int l = turnLeftSpin_  ? turnLeftSpin_->value()  : 1000;
    int r = turnRightSpin_ ? turnRightSpin_->value() : 1150;
    cmd_.sendCommand(proto::CmdSetTurnTime{static_cast<uint16_t>(l), static_cast<uint16_t>(r)});
    cmd_.sendCommand(proto::CmdTurn90{left});
}

void MainWindow::onSpeedChanged(int value) {
    if (value < 10) value = 10;
    if (value > 100) value = 100;
    if (speed_ == value) return;
    speed_ = static_cast<uint8_t>(value);
    if (speedSlider_ && speedSlider_->value() != value) {
        QSignalBlocker b1(speedSlider_);
        speedSlider_->setValue(value);
    }
    if (speedSpin_ && speedSpin_->value() != value) {
        QSignalBlocker b2(speedSpin_);
        speedSpin_->setValue(value);
    }
    if (trimValueLabel_) updateTrimLabels();
    if (heldDir_ != MoveDirection::Stop) sendMove(heldDir_);
}

void MainWindow::sendMove(MoveDirection d) {
    // В Emergency робот не трогаем: выход из аварийного режима — только Idle
    // (кнопка ⟲ Сброс). Иначе E-STOP можно было бы обойти движением.
    if (lastTelem_.mode == RobotMode::Emergency) {
        statusLabel_->setText("АВАРИЙНЫЙ РЕЖИМ — нажмите ⟲ Сброс (Idle)");
        return;
    }
    if (d != MoveDirection::Stop && lastTelem_.mode != RobotMode::Manual) {
        cmd_.sendCommand(proto::CmdSetMode{RobotMode::Manual});
    }
    heldDir_ = d;
    cmd_.sendCommand(proto::CmdMove{d, speed_});

    if (d == MoveDirection::Stop) keepAlive_->stop();
    else keepAlive_->start();
}

void MainWindow::sendCameraMove(CameraAxis axis, int delta) {
    cmd_.sendCommand(proto::CmdCamera{axis, static_cast<int16_t>(delta)});
}

void MainWindow::toggleEmergency() {
    // Повторное нажатие сбрасывает аварийный режим: без комбобокса режимов
    // другого способа выйти из Emergency нет (робот выходит только в Idle).
    if (lastTelem_.mode == RobotMode::Emergency) {
        cmd_.sendCommand(proto::CmdSetMode{RobotMode::Idle});
        statusLabel_->setText("Статус: сброс аварийного режима");
    } else {
        cmd_.sendCommand(proto::CmdEmergency{});
    }
}

void MainWindow::onConnected() {
    connectBtn_->setText("Disconnect");
    connectBtn_->setEnabled(true);
    statusLabel_->setText("Статус: подключено");
    cmd_.sendCommand(proto::CmdRequestLogs{});
    sendTrim();
    cmd_.sendCommand(proto::CmdSetManualUnlock{manualUnlocked_});
    recordingView_->setConnected(true);
    batchView_->setConnected(true);
}

void MainWindow::onDisconnected() {
    // Если пользователь хочет соединение — кнопка становится «Cancel»:
    // нажатие остановит авто-переподключение.
    connectBtn_->setText(wantConnected_ ? "Cancel" : "Connect");
    keepAlive_->stop();
    manualUnlocked_ = false;
    updateUnlockButton();
    recordingView_->setConnected(false);
    batchView_->setConnected(false);
    if (wantConnected_) {
        statusLabel_->setText("Статус: нет связи — переподключаюсь…");
    } else {
        statusLabel_->setText("Статус: отключено");
    }
}

void MainWindow::onTelemetry(const proto::Telemetry& t) {
    lastTelem_ = t;
    if (batchView_) batchView_->onTelemetry(t);
    if (t.mode == RobotMode::Emergency) {
        statusLabel_->setText("АВАРИЙНЫЙ РЕЖИМ — нажмите ⟲ Сброс (Idle)");
    } else {
        QString s = "Статус: " + QString::fromUtf8(modeToString(t.mode));
        if (t.mode == RobotMode::Manual) {
            s += QString(" | %1 см").arg(t.ultrasonicCm, 0, 'f', 0);
            if (t.manualUnlocked)      s += " | разблокировано";
            else if (t.manualBlocked)  s += " | БЛОКИРОВКА";
        }
        statusLabel_->setText(s);
    }
}

void MainWindow::onEvent(const QString& name, const QJsonObject& data) {
    if (name == proto::EVT_OBSTACLE) {
        statusLabel_->setText("ПРЕПЯТСТВИЕ! " + QString::number(data.value("dist").toDouble()) + " см");
    } else if (name == proto::EVT_LOST_LINK) {
        statusLabel_->setText("НЕТ СВЯЗИ - запись видео на роботе");
    } else if (name == proto::EVT_ARRIVED) {
        statusLabel_->setText("Вернулся на исходную точку");
    } else if (name == "log") {
        QString line = QString("[%1] %2").arg(data.value("tag").toString()).arg(data.value("msg").toString());
        onLogLine(line);
    }
}

void MainWindow::onLogLine(const QString& line) {
    logView_->appendPlainText(line);
}

void MainWindow::onLogDump(const QVector<QString>& lines) {
    logView_->clear();
    for (const auto& l : lines) logView_->appendPlainText(l);
}

void MainWindow::onFrame(const QImage& img) {
    videoView_->setPixmap(QPixmap::fromImage(img).scaled(videoView_->size(), Qt::KeepAspectRatio, Qt::SmoothTransformation));
}

bool MainWindow::handleControlKey(int k, bool pressed, bool autoRepeat) {
    switch (k) {
        case Qt::Key_W: case Qt::Key_S: case Qt::Key_A: case Qt::Key_D: {
            MoveDirection d = MoveDirection::Stop;
            if (k == Qt::Key_W)      d = MoveDirection::Forward;
            else if (k == Qt::Key_S) d = MoveDirection::Backward;
            else if (k == Qt::Key_A) d = MoveDirection::Left;
            else if (k == Qt::Key_D) d = MoveDirection::Right;
            if (pressed) {
                if (!keysHeld_.contains(k)) keysHeld_.insert(k);
                if (autoRepeat) return true;
                sendMove(d);
            } else {
                if (!keysHeld_.contains(k)) return true;
                keysHeld_.remove(k);
                bool otherMoveHeld = false;
                for (auto key : {Qt::Key_W, Qt::Key_S, Qt::Key_A, Qt::Key_D})
                    if (keysHeld_.contains(key)) otherMoveHeld = true;
                if (!otherMoveHeld) sendMove(MoveDirection::Stop);
            }
            return true;
        }
        case Qt::Key_Left:  if (pressed && !autoRepeat) sendCameraMove(CameraAxis::Pan,  -5); return true;
        case Qt::Key_Right: if (pressed && !autoRepeat) sendCameraMove(CameraAxis::Pan,   5); return true;
        case Qt::Key_Up:    if (pressed && !autoRepeat) sendCameraMove(CameraAxis::Tilt,  5); return true;
        case Qt::Key_Down:  if (pressed && !autoRepeat) sendCameraMove(CameraAxis::Tilt, -5); return true;
        case Qt::Key_Space:
            if (pressed && !autoRepeat) toggleEmergency();
            return true;
        case Qt::Key_Plus:
        case Qt::Key_Equal:
            if (pressed && !autoRepeat) onSpeedChanged(speed_ + 5);
            return true;
        case Qt::Key_Minus:
            if (pressed && !autoRepeat) onSpeedChanged(speed_ - 5);
            return true;
        default:
            return false;
    }
}

}
