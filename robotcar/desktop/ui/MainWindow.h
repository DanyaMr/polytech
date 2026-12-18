#pragma once

#include <QMainWindow>
#include <QTabWidget>
#include <QLabel>
#include <QPushButton>
#include <QPlainTextEdit>
#include <QLineEdit>
#include <QImage>
#include <QJsonObject>
#include <QTimer>
#include <QSlider>
#include <QSpinBox>
#include <QGroupBox>
#include "../comm/CommClients.h"
#include "RecordingTab.h"
#include "BatchTab.h"
#include "../../common/Protocol.h"
#include "../../common/Types.h"

namespace rc {

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(QWidget* parent = nullptr);
    ~MainWindow() override;

protected:
    bool eventFilter(QObject* obj, QEvent* ev) override;
    void keyPressEvent(QKeyEvent* ev) override;
    void keyReleaseEvent(QKeyEvent* ev) override;

private:
    bool handleControlKey(int key, bool pressed, bool autoRepeat);
    void releaseAllKeys();
    static bool isTextInput(const QWidget* w);
    void sendHeldMove();
    void buildControlTab();
    void buildBatchTab();
    void buildRecordingTab();
    void buildLogTab();
    void buildStatusBar();
    void connectAll();
    void doConnect();
    void sendMove(MoveDirection d);
    void onSpeedChanged(int value);
    void onTurnTimeChanged();
    void sendTurnTime();
    void tuneTurn(bool left);
    void onTrimChanged(int value);
    void onTrimBackChanged(int value);
    void updateTrimLabels();
    void sendTrim();
    void toggleUnlock();
    void updateUnlockButton();
    void toggleEmergency();
    void sendCameraMove(CameraAxis axis, int delta);
    void onTelemetry(const proto::Telemetry& t);
    void onEvent(const QString& name, const QJsonObject& data);
    void onLogLine(const QString& line);
    void onLogDump(const QVector<QString>& lines);
    void onFrame(const QImage& img);
    void onConnected();
    void onDisconnected();

    QTabWidget* tabs_{nullptr};

    QWidget*    controlTab_{nullptr};
    QLabel*     videoView_{nullptr};
    QLabel*     qualityLabel_{nullptr};
    QPushButton* btnFwd_{nullptr}, *btnBack_{nullptr}, *btnLeft_{nullptr}, *btnRight_{nullptr};
    QPushButton* btnStop_{nullptr}, *btnEStop_{nullptr};
    QPushButton* btnUnlock_{nullptr};
    QPushButton* btnThereBack_{nullptr};
    QPushButton* btnReset_{nullptr};
    QSlider*    speedSlider_{nullptr};
    QSpinBox*   speedSpin_{nullptr};
    uint8_t     speed_{27};
    QSpinBox*   turnLeftSpin_{nullptr};
    QSpinBox*   turnRightSpin_{nullptr};
    QPushButton* btnTurnTuneLeft_{nullptr}, *btnTurnTuneRight_{nullptr};
    QLabel*     turnValueLabel_{nullptr};
    QSlider*    trimSlider_{nullptr};
    QSpinBox*   trimSpin_{nullptr};
    QLabel*     trimValueLabel_{nullptr};
    QSlider*    trimBackSlider_{nullptr};
    QSpinBox*   trimBackSpin_{nullptr};
    QLabel*     trimBackValueLabel_{nullptr};
    QLabel*     statusLabel_{nullptr};

    RecordingTab* recordingView_{nullptr};
    BatchTab*     batchView_{nullptr};

    QWidget*    logTab_{nullptr};
    QPlainTextEdit* logView_{nullptr};

    QLineEdit*  hostEdit_{nullptr};
    QPushButton* connectBtn_{nullptr};
    QGroupBox*  connectBox_{nullptr};

    CommandClient cmd_;
    VideoClient   video_;
    proto::Telemetry lastTelem_{};
    int ledPattern_{0};
    bool manualUnlocked_{false};
    MoveDirection heldDir_{MoveDirection::Stop};
    QTimer* keepAlive_{nullptr};
    QTimer* reconnectTimer_{nullptr};
    bool wantConnected_{false};   // пользователь хочет соединение (включая авто-переподключение)
    QSet<int> keysHeld_;
};

}
