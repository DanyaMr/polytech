#pragma once

#include <QComboBox>
#include <QFile>
#include <QJsonObject>
#include <QLabel>
#include <QProgressBar>
#include <QPushButton>
#include <QSlider>
#include <QSpinBox>
#include <QTimer>
#include <QVector>
#include <QWidget>

namespace rc {

// Вкладка «Запись»: список видео, записанных роботом при потере связи,
// скачивание их по TCP и локальный проигрыватель (.rcv — MJPEG-контейнер).
class RecordingTab : public QWidget {
    Q_OBJECT
public:
    explicit RecordingTab(QWidget* parent = nullptr);

    void setConnected(bool on);
    void onEvent(const QString& name, const QJsonObject& data);

signals:
    void listRequested();                                  // CmdRecList
    void chunkRequested(const QString& name, qint64 off, int len);  // CmdRecFetch
    void deleteRequested(const QString& name, bool all);   // CmdRecDelete

protected:
    void resizeEvent(QResizeEvent* ev) override;

private:
    struct FrameRef { qint64 off{0}; qint32 len{0}; };

    void requestList();
    void startDownload();
    void requestNextChunk();
    void finishDownload(bool ok, const QString& err);
    void deleteSelected();
    void deleteAll();
    void loadLocal(const QString& path);
    void showFrame(int idx);
    void setPlaying(bool on);
    void openLocalDialog();
    void updateControls();

    QComboBox*    listCombo_{nullptr};
    QPushButton*  btnRefresh_{nullptr};
    QPushButton*  btnDownload_{nullptr};
    QPushButton*  btnCancel_{nullptr};
    QPushButton*  btnOpen_{nullptr};
    QPushButton*  btnDelete_{nullptr};
    QPushButton*  btnDeleteAll_{nullptr};
    QProgressBar* progress_{nullptr};
    QLabel*       status_{nullptr};
    QLabel*       view_{nullptr};
    QLabel*       frameLabel_{nullptr};
    QPushButton*  btnPlay_{nullptr};
    QSlider*      posSlider_{nullptr};
    QSpinBox*     fpsSpin_{nullptr};

    bool connected_{false};

    // Скачивание с робота
    bool    downloading_{false};
    QString pendingName_;
    QFile   pendingFile_;
    qint64  pendingOff_{0};
    qint64  pendingTotal_{0};

    // Локальный просмотр
    QString localPath_;
    QVector<FrameRef> frames_;
    QFile   playFile_;
    int     curFrame_{0};
    QTimer* playTimer_{nullptr};
};

}
