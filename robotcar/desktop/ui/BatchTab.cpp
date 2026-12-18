#include "BatchTab.h"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFont>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QListWidget>
#include <QListWidgetItem>
#include <QMessageBox>
#include <QStandardPaths>
#include <QVBoxLayout>

namespace rc {

static QString stepLabel(proto::BatchStepType t) {
    switch (t) {
        case proto::BatchStepType::ForwardUntilWall: return "Вперёд до стены";
        case proto::BatchStepType::TurnLeft:         return "Поворот налево";
        case proto::BatchStepType::TurnRight:        return "Поворот направо";
    }
    return "?";
}

static QString stepCode(proto::BatchStepType t) {
    switch (t) {
        case proto::BatchStepType::ForwardUntilWall: return "F";
        case proto::BatchStepType::TurnLeft:         return "L";
        case proto::BatchStepType::TurnRight:        return "R";
    }
    return "F";
}

static bool stepFromCode(const QString& s, proto::BatchStepType& out) {
    if (s == "F") { out = proto::BatchStepType::ForwardUntilWall; return true; }
    if (s == "L") { out = proto::BatchStepType::TurnLeft;         return true; }
    if (s == "R") { out = proto::BatchStepType::TurnRight;        return true; }
    return false;
}

static QString reasonText(const QString& reason) {
    if (reason == "estop")  return "E-STOP";
    if (reason == "manual") return "ручное управление";
    if (reason == "done")   return "готово";
    return reason.isEmpty() ? "прервано" : reason;
}

static proto::BatchStepType itemType(const QListWidgetItem* item) {
    return static_cast<proto::BatchStepType>(item->data(Qt::UserRole).toInt());
}

BatchTab::BatchTab(QWidget* parent) : QWidget(parent) {
    auto* root = new QVBoxLayout(this);

    auto* hint = new QLabel(
        "Соберите последовательность шагов и нажмите «Запустить».\n"
        "Сценарий уходит на робота одним пакетом и выполняется автономно "
        "(даже при обрыве связи).");
    hint->setStyleSheet("color:#888;font-size:11px;");
    root->addWidget(hint);

    auto* addRow = new QHBoxLayout;
    btnAddF_ = new QPushButton("+ Вперёд до стены");
    btnAddL_ = new QPushButton("+ Поворот налево");
    btnAddR_ = new QPushButton("+ Поворот направо");
    addRow->addWidget(btnAddF_);
    addRow->addWidget(btnAddL_);
    addRow->addWidget(btnAddR_);
    addRow->addStretch();
    root->addLayout(addRow);

    list_ = new QListWidget;
    list_->setAlternatingRowColors(true);
    list_->setSelectionMode(QAbstractItemView::SingleSelection);
    root->addWidget(list_, 1);

    auto* editRow = new QHBoxLayout;
    btnUp_    = new QPushButton("↑ Вверх");
    btnDown_  = new QPushButton("↓ Вниз");
    btnDel_   = new QPushButton("Удалить");
    btnClear_ = new QPushButton("Очистить");
    editRow->addWidget(btnUp_);
    editRow->addWidget(btnDown_);
    editRow->addWidget(btnDel_);
    editRow->addWidget(btnClear_);
    editRow->addStretch();
    root->addLayout(editRow);

    auto* runRow = new QHBoxLayout;
    btnRun_  = new QPushButton("▶ Запустить");
    btnStop_ = new QPushButton("■ Стоп");
    btnRun_->setMinimumHeight(30);
    btnStop_->setMinimumHeight(30);
    btnRun_->setStyleSheet("background:#2e7d32;color:white;font-weight:bold;padding:6px;");
    btnStop_->setStyleSheet("background:#c62828;color:white;font-weight:bold;padding:6px;");
    runRow->addWidget(btnRun_, 2);
    runRow->addWidget(btnStop_, 1);
    root->addLayout(runRow);

    status_ = new QLabel;
    status_->setStyleSheet("color:#ccc;font-size:11px;");
    root->addWidget(status_);

    for (auto* b : {btnAddF_, btnAddL_, btnAddR_, btnUp_, btnDown_,
                    btnDel_, btnClear_, btnRun_, btnStop_}) {
        b->setFocusPolicy(Qt::NoFocus);
    }

    connect(btnAddF_, &QPushButton::clicked, this, [this]{ addStep(proto::BatchStepType::ForwardUntilWall); });
    connect(btnAddL_, &QPushButton::clicked, this, [this]{ addStep(proto::BatchStepType::TurnLeft); });
    connect(btnAddR_, &QPushButton::clicked, this, [this]{ addStep(proto::BatchStepType::TurnRight); });
    connect(btnUp_,    &QPushButton::clicked, this, [this]{ moveCurrent(-1); });
    connect(btnDown_,  &QPushButton::clicked, this, [this]{ moveCurrent(1); });
    connect(btnDel_,   &QPushButton::clicked, this, &BatchTab::deleteCurrent);
    connect(btnClear_, &QPushButton::clicked, this, &BatchTab::clearAll);
    connect(btnRun_,   &QPushButton::clicked, this, &BatchTab::startRun);
    connect(btnStop_,  &QPushButton::clicked, this, &BatchTab::stopRun);
    connect(list_, &QListWidget::currentRowChanged, this, [this]{ updateControls(); });

    loadFromFile();
    renumber();
    updateControls();
    refreshStatus();
}

QString BatchTab::filePath() const {
    QString dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    if (dir.isEmpty()) dir = QDir::homePath() + "/.robotcar";
    return dir + "/batch.json";
}

void BatchTab::loadFromFile() {
    QFile f(filePath());
    if (!f.open(QIODevice::ReadOnly)) return;
    auto doc = QJsonDocument::fromJson(f.readAll());
    if (!doc.isObject()) return;
    const auto arr = doc.object().value("steps").toArray();
    for (const auto& v : arr) {
        proto::BatchStepType t;
        if (!stepFromCode(v.toString(), t)) continue;
        auto* item = new QListWidgetItem;
        item->setData(Qt::UserRole, static_cast<int>(t));
        list_->addItem(item);
    }
}

void BatchTab::saveToFile() const {
    QJsonArray arr;
    for (int i = 0; i < list_->count(); ++i)
        arr.append(stepCode(itemType(list_->item(i))));

    QJsonObject o;
    o["version"] = 1;
    o["steps"] = arr;

    QFileInfo fi(filePath());
    QDir().mkpath(fi.absolutePath());
    QFile f(filePath());
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) return;
    f.write(QJsonDocument(o).toJson(QJsonDocument::Compact));
}

void BatchTab::renumber() {
    for (int i = 0; i < list_->count(); ++i) {
        auto* item = list_->item(i);
        item->setText(QString("%1. %2").arg(i + 1).arg(stepLabel(itemType(item))));
    }
}

void BatchTab::addStep(proto::BatchStepType type) {
    if (running_) return;
    auto* item = new QListWidgetItem;
    item->setData(Qt::UserRole, static_cast<int>(type));
    list_->addItem(item);
    list_->setCurrentItem(item);
    renumber();
    lastReason_.clear();
    saveToFile();
    updateControls();
    refreshStatus();
}

void BatchTab::moveCurrent(int delta) {
    if (running_) return;
    const int row = list_->currentRow();
    const int dst = row + delta;
    if (row < 0 || dst < 0 || dst >= list_->count()) return;
    auto* item = list_->takeItem(row);
    list_->insertItem(dst, item);
    list_->setCurrentRow(dst);
    renumber();
    saveToFile();
    updateControls();
}

void BatchTab::deleteCurrent() {
    if (running_) return;
    const int row = list_->currentRow();
    if (row < 0) return;
    delete list_->takeItem(row);
    renumber();
    lastReason_.clear();
    saveToFile();
    updateControls();
    refreshStatus();
}

void BatchTab::clearAll() {
    if (running_ || list_->count() == 0) return;
    if (QMessageBox::question(this, "Очистить сценарий?",
                              "Удалить все шаги из сценария?",
                              QMessageBox::Yes | QMessageBox::No, QMessageBox::No)
        != QMessageBox::Yes) return;
    list_->clear();
    lastReason_.clear();
    saveToFile();
    updateControls();
    refreshStatus();
}

std::vector<proto::BatchStep> BatchTab::collectSteps() const {
    std::vector<proto::BatchStep> steps;
    steps.reserve(static_cast<size_t>(list_->count()));
    for (int i = 0; i < list_->count(); ++i)
        steps.push_back(proto::BatchStep{itemType(list_->item(i))});
    return steps;
}

void BatchTab::startRun() {
    if (!connected_ || running_) return;
    auto steps = collectSteps();
    if (steps.empty()) return;
    lastReason_.clear();
    runningStepText_.clear();
    runRequestedAt_.start();
    setRunning(true);
    refreshStatus();
    emit runRequested(steps);
}

void BatchTab::stopRun() {
    if (!connected_) return;
    status_->setText("Останавливаю сценарий…");
    emit stopRequested();
}

void BatchTab::setRunning(bool on) {
    if (running_ == on) return;
    running_ = on;
    if (on) {
        runningStepText_.clear();
    } else {
        runningStepText_.clear();
        for (int i = 0; i < list_->count(); ++i) {
            auto* item = list_->item(i);
            QFont f = item->font();
            f.setBold(false);
            item->setFont(f);
        }
    }
    updateControls();
    refreshStatus();
}

void BatchTab::setConnected(bool on) {
    connected_ = on;
    updateControls();
    refreshStatus();
}

void BatchTab::updateControls() {
    const bool canEdit = !running_;
    const int row = list_->currentRow();
    const int n = list_->count();

    btnAddF_->setEnabled(canEdit);
    btnAddL_->setEnabled(canEdit);
    btnAddR_->setEnabled(canEdit);
    btnUp_->setEnabled(canEdit && row > 0);
    btnDown_->setEnabled(canEdit && row >= 0 && row < n - 1);
    btnDel_->setEnabled(canEdit && row >= 0);
    btnClear_->setEnabled(canEdit && n > 0);
    btnRun_->setEnabled(connected_ && !running_ && n > 0);
    btnStop_->setEnabled(connected_ && running_);
}

void BatchTab::refreshStatus() {
    if (running_) {
        if (!connected_) {
            status_->setText("Связь потеряна — сценарий продолжается на роботе");
        } else if (!runningStepText_.isEmpty()) {
            status_->setText(runningStepText_);
        } else {
            status_->setText("Сценарий выполняется…");
        }
        return;
    }
    if (!lastReason_.isEmpty()) {
        status_->setText(lastReason_);
        return;
    }
    if (!connected_) {
        status_->setText("Нет связи — сценарий можно подготовить, запуск недоступен");
        return;
    }
    const int n = list_->count();
    status_->setText(n ? QString("Шагов: %1").arg(n)
                       : "Добавьте шаги и нажмите «Запустить»");
}

void BatchTab::onEvent(const QString& name, const QJsonObject& data) {
    if (name == proto::EVT_BATCH_STEP) {
        const int index = data.value("index").toInt(-1);
        const int total = data.value("total").toInt(0);
        proto::BatchStepType t;
        const QString code = data.value("step").toString();
        const QString label = stepFromCode(code, t) ? stepLabel(t) : code;

        setRunning(true);
        runningStepText_ = QString("Шаг %1/%2: %3").arg(index + 1).arg(total).arg(label);

        for (int i = 0; i < list_->count(); ++i) {
            auto* item = list_->item(i);
            QFont f = item->font();
            f.setBold(i == index);
            item->setFont(f);
        }
        refreshStatus();
    } else if (name == proto::EVT_BATCH_DONE) {
        const bool ok = data.value("ok").toBool(false);
        lastReason_ = ok ? "Готово"
                         : QString("Прервано: %1").arg(reasonText(data.value("reason").toString()));
        setRunning(false);
        refreshStatus();
    }
}

void BatchTab::onTelemetry(const proto::Telemetry& t) {
    if (t.mode == RobotMode::Batch) {
        if (!running_) {
            setRunning(true);
        } else if (runningStepText_.isEmpty() && t.batchTotal > 0) {
            runningStepText_ = QString("Шаг %1/%2…").arg(t.batchIdx).arg(t.batchTotal);
            refreshStatus();
        }
        updateControls();
        return;
    }


    if (running_ && runRequestedAt_.isValid() && runRequestedAt_.elapsed() > 2000) {
        lastReason_ = "Сценарий завершён";
        setRunning(false);
        refreshStatus();
    }
}

}
