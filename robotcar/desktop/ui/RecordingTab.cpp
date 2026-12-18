#include "RecordingTab.h"
#include "../../common/Protocol.h"
#include <QDir>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QImage>
#include <QJsonArray>
#include <QMessageBox>
#include <QPixmap>
#include <QResizeEvent>
#include <QSignalBlocker>
#include <QStandardPaths>
#include <QVBoxLayout>
#include <QtEndian>
#include <cstring>

namespace rc {

static QString recordingsSaveDir() {
    QString base = QStandardPaths::writableLocation(QStandardPaths::MoviesLocation);
    if (base.isEmpty()) base = QStandardPaths::writableLocation(QStandardPaths::HomeLocation);
    return base + "/RobotCar";
}

RecordingTab::RecordingTab(QWidget* parent) : QWidget(parent) {
    auto* root = new QVBoxLayout(this);

    auto* top = new QHBoxLayout;
    top->addWidget(new QLabel("Записи робота:"));
    listCombo_ = new QComboBox;
    listCombo_->setMinimumWidth(280);
    top->addWidget(listCombo_, 1);
    btnRefresh_  = new QPushButton("Обновить");
    btnDownload_ = new QPushButton("Скачать");
    btnCancel_   = new QPushButton("Отмена");
    btnOpen_     = new QPushButton("Открыть файл…");
    btnDelete_   = new QPushButton("🗑 Удалить");
    btnDeleteAll_ = new QPushButton("🗑 Удалить все");
    btnCancel_->setEnabled(false);
    btnDelete_->setToolTip("Удалить выбранную запись с SD-карты робота");
    btnDeleteAll_->setToolTip("Удалить все записи с SD-карты робота");
    for (auto* b : {btnRefresh_, btnDownload_, btnCancel_, btnOpen_, btnDelete_, btnDeleteAll_}) {
        b->setFocusPolicy(Qt::NoFocus);
        top->addWidget(b);
    }
    root->addLayout(top);

    progress_ = new QProgressBar;
    progress_->setRange(0, 100);
    progress_->setValue(0);
    progress_->setTextVisible(true);
    root->addWidget(progress_);

    view_ = new QLabel;
    view_->setAlignment(Qt::AlignCenter);
    view_->setMinimumSize(480, 360);
    view_->setStyleSheet("background:black;color:#555;font-size:14px;");
    view_->setText("Записей нет\nСкачайте запись с робота или откройте файл");
    root->addWidget(view_, 1);

    auto* bottom = new QHBoxLayout;
    btnPlay_ = new QPushButton("▶ Воспроизвести");
    btnPlay_->setFocusPolicy(Qt::NoFocus);
    btnPlay_->setEnabled(false);
    posSlider_ = new QSlider(Qt::Horizontal);
    posSlider_->setRange(0, 0);
    posSlider_->setEnabled(false);
    frameLabel_ = new QLabel("—");
    bottom->addWidget(btnPlay_);
    bottom->addWidget(posSlider_, 1);
    bottom->addWidget(frameLabel_);
    bottom->addWidget(new QLabel("FPS"));
    fpsSpin_ = new QSpinBox;
    fpsSpin_->setRange(1, 30);
    fpsSpin_->setValue(8);
    fpsSpin_->setFocusPolicy(Qt::StrongFocus);
    bottom->addWidget(fpsSpin_);
    root->addLayout(bottom);

    status_ = new QLabel("Нет связи с роботом");
    root->addWidget(status_);

    playTimer_ = new QTimer(this);
    connect(playTimer_, &QTimer::timeout, this, [this]{
        if (frames_.isEmpty()) { setPlaying(false); return; }
        int next = curFrame_ + 1;
        if (next >= frames_.size()) { setPlaying(false); showFrame(frames_.size() - 1); return; }
        showFrame(next);
    });
    connect(fpsSpin_, QOverload<int>::of(&QSpinBox::valueChanged), this, [this](int fps){
        if (playTimer_->isActive()) playTimer_->setInterval(qMax(1, 1000 / fps));
    });
    connect(btnPlay_, &QPushButton::clicked, this, [this]{ setPlaying(!playTimer_->isActive()); });
    connect(posSlider_, &QSlider::sliderMoved, this, [this](int v){
        setPlaying(false);
        showFrame(v);
    });
    connect(btnRefresh_,  &QPushButton::clicked, this, &RecordingTab::requestList);
    connect(btnDownload_, &QPushButton::clicked, this, &RecordingTab::startDownload);
    connect(btnCancel_,   &QPushButton::clicked, this, [this]{ finishDownload(false, "Отменено"); });
    connect(btnOpen_,     &QPushButton::clicked, this, &RecordingTab::openLocalDialog);
    connect(btnDelete_,   &QPushButton::clicked, this, &RecordingTab::deleteSelected);
    connect(btnDeleteAll_, &QPushButton::clicked, this, &RecordingTab::deleteAll);

    updateControls();
}

void RecordingTab::updateControls() {
    btnRefresh_->setEnabled(connected_ && !downloading_);
    btnDownload_->setEnabled(connected_ && !downloading_ && listCombo_->count() > 0);
    btnCancel_->setEnabled(downloading_);
    btnDelete_->setEnabled(connected_ && !downloading_ && listCombo_->count() > 0);
    btnDeleteAll_->setEnabled(connected_ && !downloading_ && listCombo_->count() > 0);
    btnPlay_->setEnabled(!frames_.isEmpty());
    posSlider_->setEnabled(!frames_.isEmpty());
}

void RecordingTab::setConnected(bool on) {
    connected_ = on;
    if (!on) {
        status_->setText("Нет связи с роботом — записи доступны после подключения");
        if (downloading_) finishDownload(false, "Связь потеряна");
        setPlaying(false);
    } else {
        status_->setText("Подключено — запрашиваю список записей…");
        requestList();
    }
    updateControls();
}

void RecordingTab::requestList() {
    if (!connected_) return;
    emit listRequested();
}

void RecordingTab::onEvent(const QString& name, const QJsonObject& data) {
    if (name == proto::EVT_REC_LIST) {
        listCombo_->clear();
        int n = 0;
        for (const auto& v : data.value("files").toArray()) {
            auto o = v.toObject();
            QString fname = o.value("name").toString();
            qint64 size = static_cast<qint64>(o.value("size").toDouble());
            listCombo_->addItem(QString("%1  (%2 МБ)").arg(fname).arg(size / (1024.0 * 1024.0), 0, 'f', 1),
                                fname);
            ++n;
        }
        if (data.value("recording").toBool()) {
            status_->setText(QString("Подключено. Робот ПИШЕТ видео прямо сейчас (%1 записей)").arg(n));
        } else {
            status_->setText(QString("Подключено. Записей на роботе: %1").arg(n));
        }
        if (n == 0) listCombo_->setPlaceholderText("записей нет");
        updateControls();
    } else if (name == proto::EVT_REC_CHUNK) {
        if (!downloading_ || data.value("name").toString() != pendingName_) return;
        QByteArray chunk = QByteArray::fromBase64(data.value("data").toString().toLatin1());
        qint64 total = static_cast<qint64>(data.value("total").toDouble());
        bool eof = data.value("eof").toBool();
        if (chunk.isEmpty() && !eof) {
            finishDownload(false, "Пустой кусок от робота");
            return;
        }
        if (chunk.isEmpty() && total == 0) {
            finishDownload(false, "Файл пустой");
            return;
        }
        if (pendingFile_.write(chunk) != chunk.size()) {
            finishDownload(false, "Ошибка записи на диск");
            return;
        }
        pendingTotal_ = total;
        pendingOff_ += chunk.size();
        int pct = total > 0 ? static_cast<int>(pendingOff_ * 100 / total) : 0;
        progress_->setValue(qBound(0, pct, 100));
        status_->setText(QString("Скачано %1 из %2 МБ")
                             .arg(pendingOff_ / (1024.0 * 1024.0), 0, 'f', 2)
                             .arg(total  / (1024.0 * 1024.0), 0, 'f', 2));
        if (eof) finishDownload(true, QString());
        else requestNextChunk();
    } else if (name == proto::EVT_REC_ERROR) {
        if (downloading_ && data.value("name").toString() == pendingName_) {
            finishDownload(false, data.value("msg").toString());
        } else {
            status_->setText("Ошибка: " + data.value("msg").toString());
        }
    } else if (name == proto::EVT_REC_DELETED) {
        const int deleted = data.value("deleted").toInt();
        const QString msg = data.value("msg").toString();
        status_->setText(QString("Удаление на роботе: %1").arg(msg));
        requestList();   // обновляем список после удаления
    }
}

void RecordingTab::deleteSelected() {
    if (!connected_) return;
    QString name = listCombo_->currentData().toString();
    if (name.isEmpty()) {
        status_->setText("Выберите запись из списка");
        return;
    }
    auto answer = QMessageBox::question(
        this, "Удалить запись?",
        QString("Удалить на роботе запись «%1»?\nФайл будет стёрт с SD-карты.").arg(name),
        QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
    if (answer != QMessageBox::Yes) return;
    status_->setText(QString("Удаляю «%1» на роботе…").arg(name));
    emit deleteRequested(name, false);
}

void RecordingTab::deleteAll() {
    if (!connected_) return;
    if (listCombo_->count() == 0) {
        status_->setText("На роботе нет записей");
        return;
    }
    auto answer = QMessageBox::question(
        this, "Удалить все записи?",
        QString("Удалить на роботе все записи (%1 шт.)?\nФайлы будут стёрты с SD-карты.")
            .arg(listCombo_->count()),
        QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
    if (answer != QMessageBox::Yes) return;
    status_->setText("Удаляю все записи на роботе…");
    emit deleteRequested(QString(), true);
}

void RecordingTab::startDownload() {
    if (!connected_ || downloading_) return;
    QString name = listCombo_->currentData().toString();
    if (name.isEmpty()) {
        status_->setText("Выберите запись из списка");
        return;
    }
    QString dir = recordingsSaveDir();
    QDir().mkpath(dir);
    pendingName_ = name;
    pendingOff_  = 0;
    pendingTotal_ = 0;
    pendingFile_.setFileName(dir + "/" + name);
    if (!pendingFile_.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        status_->setText("Не могу открыть файл: " + pendingFile_.fileName());
        return;
    }
    downloading_ = true;
    progress_->setValue(0);
    status_->setText("Скачиваю " + name + "…");
    updateControls();
    requestNextChunk();
}

void RecordingTab::requestNextChunk() {
    if (!downloading_) return;
    emit chunkRequested(pendingName_, pendingOff_, 32768);
}

void RecordingTab::finishDownload(bool ok, const QString& err) {
    QString path = pendingFile_.fileName();
    pendingFile_.close();
    downloading_ = false;
    updateControls();
    if (!ok) {
        status_->setText("Скачивание прервано: " + err);
        return;
    }
    progress_->setValue(100);
    status_->setText("Скачано: " + path);
    loadLocal(path);
}

void RecordingTab::loadLocal(const QString& path) {
    setPlaying(false);
    frames_.clear();
    if (playFile_.isOpen()) playFile_.close();

    localPath_ = path;
    playFile_.setFileName(path);
    if (!playFile_.open(QIODevice::ReadOnly)) {
        status_->setText("Не могу открыть " + path);
        view_->setText("Ошибка открытия файла");
        updateControls();
        return;
    }
    char hdr[8];
    if (playFile_.read(hdr, 8) != 8 || std::memcmp(hdr, "RCV1", 4) != 0) {
        status_->setText("Файл не в формате RCV: " + path);
        view_->setText("Неизвестный формат файла");
        playFile_.close();
        updateControls();
        return;
    }
    int fps = static_cast<unsigned char>(hdr[4]);
    if (fps >= 1 && fps <= 30) fpsSpin_->setValue(fps);

    while (!playFile_.atEnd()) {
        char lenBuf[4];
        if (playFile_.read(lenBuf, 4) != 4) break;
        quint32 len = qFromLittleEndian<quint32>(reinterpret_cast<uchar*>(lenBuf));
        if (len == 0 || len > 32u * 1024u * 1024u) break;
        qint64 payload = playFile_.pos();
        if (payload + len > playFile_.size()) break;
        frames_.append({payload, static_cast<qint32>(len)});
        playFile_.seek(payload + len);
    }

    curFrame_ = 0;
    posSlider_->setRange(0, qMax(0, frames_.size() - 1));
    posSlider_->setValue(0);
    frameLabel_->setText(QString("0 / %1").arg(frames_.size()));
    status_->setText(QString("%1 — кадров: %2").arg(path).arg(frames_.size()));
    showFrame(0);
    updateControls();
}

void RecordingTab::showFrame(int idx) {
    if (idx < 0 || idx >= frames_.size() || !playFile_.isOpen()) return;
    const FrameRef f = frames_[idx];
    if (!playFile_.seek(f.off)) return;
    QByteArray jpeg = playFile_.read(f.len);
    QImage img;
    if (!img.loadFromData(jpeg, "JPEG")) {
        status_->setText(QString("Не удалось декодировать кадр %1").arg(idx));
        return;
    }
    curFrame_ = idx;
    if (!posSlider_->isSliderDown()) {
        QSignalBlocker b(posSlider_);
        posSlider_->setValue(idx);
    }
    frameLabel_->setText(QString("%1 / %2").arg(idx + 1).arg(frames_.size()));
    view_->setPixmap(QPixmap::fromImage(img)
                         .scaled(view_->size(), Qt::KeepAspectRatio, Qt::SmoothTransformation));
}

void RecordingTab::setPlaying(bool on) {
    if (on && frames_.isEmpty()) return;
    if (on) {
        if (curFrame_ >= frames_.size() - 1) showFrame(0);
        playTimer_->start(qMax(1, 1000 / fpsSpin_->value()));
        btnPlay_->setText("⏸ Пауза");
    } else {
        playTimer_->stop();
        btnPlay_->setText("▶ Воспроизвести");
    }
}

void RecordingTab::openLocalDialog() {
    QString dir = recordingsSaveDir();
    if (!QDir(dir).exists()) dir = QDir::homePath();
    QString path = QFileDialog::getOpenFileName(this, "Открыть запись", dir,
                                                "Записи robotcar (*.rcv);;Все файлы (*)");
    if (!path.isEmpty()) loadLocal(path);
}

void RecordingTab::resizeEvent(QResizeEvent* ev) {
    QWidget::resizeEvent(ev);
    // Перерисовать текущий кадр под новый размер (если не играет — он статичен).
    if (!playTimer_->isActive()) showFrame(curFrame_);
}

}
