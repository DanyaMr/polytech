#pragma once

#include "../../common/Protocol.h"
#include <QElapsedTimer>
#include <QJsonObject>
#include <QLabel>
#include <QPushButton>
#include <QWidget>
#include <vector>

class QListWidget;

namespace rc {

// Вкладка «Сценарий»: конструктор пакетной команды.
// Пользователь собирает последовательность шагов (вперёд до стены / повороты),
// нажимает «Запустить» — весь сценарий уходит на робот одним пакетом и
// выполняется автономно (переживает обрыв связи). Сценарий сохраняется в JSON.
class BatchTab : public QWidget {
    Q_OBJECT
public:
    explicit BatchTab(QWidget* parent = nullptr);

    void setConnected(bool on);
    void onTelemetry(const proto::Telemetry& t);

public slots:
    void onEvent(const QString& name, const QJsonObject& data);

signals:
    void runRequested(const std::vector<proto::BatchStep>& steps);
    void stopRequested();

private:
    void addStep(proto::BatchStepType type);
    void moveCurrent(int delta);
    void deleteCurrent();
    void clearAll();
    void startRun();
    void stopRun();
    void setRunning(bool on);
    void updateControls();
    void refreshStatus();
    void renumber();
    void saveToFile() const;
    void loadFromFile();
    std::vector<proto::BatchStep> collectSteps() const;
    QString filePath() const;

    QListWidget* list_{nullptr};
    QPushButton* btnAddF_{nullptr};
    QPushButton* btnAddL_{nullptr};
    QPushButton* btnAddR_{nullptr};
    QPushButton* btnUp_{nullptr};
    QPushButton* btnDown_{nullptr};
    QPushButton* btnDel_{nullptr};
    QPushButton* btnClear_{nullptr};
    QPushButton* btnRun_{nullptr};
    QPushButton* btnStop_{nullptr};
    QLabel* status_{nullptr};

    bool connected_{false};
    bool running_{false};
    QElapsedTimer runRequestedAt_;
    QString runningStepText_;
    QString lastReason_;
};

}
