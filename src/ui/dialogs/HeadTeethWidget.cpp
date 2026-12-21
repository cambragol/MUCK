#include "HeadTeethWidget.h"

#include "ui/theme/ThemeManager.h"

#include <QGridLayout>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QLabel>
#include <QPainter>
#include <QPixmap>
#include <QPushButton>
#include <QSlider>
#include <QTimer>
#include <QVBoxLayout>

namespace geck {

using namespace ui::constants;

namespace {

    constexpr int PICTURE_W = 276;
    constexpr int PICTURE_H = 190;
    constexpr int BACK_LEAST = 0; ///< thousandths of the head's measure
    constexpr int BACK_MOST = 20;
    constexpr int SHOW_MOST = 150; ///< percent
    constexpr int SETTLE_MS = 500; ///< the pictures are asked for once a slider has stood still this long

} // namespace

QString HeadTeeth::text() const {
    return QString("%1,%2").arg(back, 0, 'f', 4).arg(show, 0, 'f', 2);
}

bool HeadTeeth::read(const QJsonValue& json, HeadTeeth& out) {
    const QJsonObject o = json.toObject();
    if (!o.value("back").isDouble() || !o.value("show").isDouble()) {
        return false;
    }
    out.back = o.value("back").toDouble();
    out.show = o.value("show").toDouble();
    return true;
}

HeadTeethWidget::HeadTeethWidget(QWidget* parent)
    : QWidget(parent) {
    auto* main = new QVBoxLayout(this);
    main->setContentsMargins(0, 0, 0, 0);
    main->setSpacing(ui::theme::spacing::NORMAL);
    auto* pictures = new QGridLayout();
    pictures->setSpacing(ui::theme::spacing::TIGHT);
    for (int n = 0; n < 4; ++n) {
        auto* picture = new QLabel();
        picture->setObjectName(QString("mouthPicture%1").arg(n));
        picture->setFixedSize(PICTURE_W, PICTURE_H);
        picture->setAlignment(Qt::AlignCenter);
        picture->setStyleSheet("QLabel { background: #1e1e1e; color: #ddd; }");
        auto* name = new QLabel();
        name->setAlignment(Qt::AlignCenter);
        pictures->addWidget(picture, (n / 2) * 2, n % 2);
        pictures->addWidget(name, (n / 2) * 2 + 1, n % 2);
        _pictures << picture;
        _names << name;
    }
    main->addLayout(pictures);

    auto* grid = new QGridLayout();
    const auto slider = [&](int row, const QString& title, const QString& least, const QString& most, const char* name, int lo, int hi, QLabel*& label) {
        grid->addWidget(new QLabel(title), row, 0);
        grid->addWidget(new QLabel(least), row, 1);
        auto* s = new QSlider(Qt::Horizontal);
        s->setObjectName(name);
        s->setRange(lo, hi);
        grid->addWidget(s, row, 2);
        grid->addWidget(new QLabel(most), row, 3);
        label = new QLabel();
        label->setMinimumWidth(44);
        label->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        grid->addWidget(label, row, 4);
        return s;
    };
    _backSlider = slider(0, "Teeth:", "Forward", "Back", "teethBackSlider", BACK_LEAST, BACK_MOST, _backLabel);
    _backSlider->setToolTip("How far behind the lips the teeth stand. Move them back if they come through the lips");
    _showSlider = slider(1, "Showing:", "None", "More", "teethShowSlider", 0, SHOW_MOST, _showLabel);
    _showSlider->setToolTip("How much of the teeth shows when the mouth opens");
    main->addLayout(grid);

    auto* row = new QHBoxLayout();
    _stateLabel = new QLabel();
    _stateLabel->setObjectName("teethState");
    _stateLabel->setWordWrap(true);
    row->addWidget(_stateLabel, 1);
    _resetButton = new QPushButton("Reset");
    _resetButton->setObjectName("teethResetButton");
    row->addWidget(_resetButton);
    main->addLayout(row);

    _timer = new QTimer(this);
    _timer->setSingleShot(true);
    _timer->setInterval(SETTLE_MS);
    connect(_timer, &QTimer::timeout, this, &HeadTeethWidget::refresh);
    connect(_backSlider, &QSlider::valueChanged, this, &HeadTeethWidget::changed);
    connect(_showSlider, &QSlider::valueChanged, this, &HeadTeethWidget::changed);
    connect(_resetButton, &QPushButton::clicked, this, [this]() {
        setTeeth(HeadTeeth());
        emit teethChanged();
        refresh();
    });
    setTeeth(HeadTeeth());
    setReady(false);
}

void HeadTeethWidget::changed() {
    if (_setting) {
        return;
    }
    _teeth.back = _backSlider->value() / 1000.0;
    _teeth.show = _showSlider->value() / 100.0;
    refreshLabels();
    emit teethChanged();
    _timer->start();
}

void HeadTeethWidget::setTeeth(const HeadTeeth& teeth) {
    _teeth = teeth;
    _setting = true;
    _backSlider->setValue(qRound(teeth.back * 1000.0));
    _showSlider->setValue(qRound(teeth.show * 100.0));
    _setting = false;
    refreshLabels();
}

void HeadTeethWidget::setOn(bool on) {
    _on = on;
    refreshLabels();
}

void HeadTeethWidget::setReady(bool ready) {
    _ready = ready;
    if (!ready) {
        _waiting = false;
        _closed = _open = -1;
        for (int n = 0; n < _pictures.size(); ++n) {
            _pictures[n]->setPixmap(QPixmap());
            _names[n]->clear();
        }
    }
    setStale();
}

void HeadTeethWidget::setStale() {
    _shown.clear();
    _asked.clear(); // pictures being drawn now are of the face as it was
    refreshLabels();
}

void HeadTeethWidget::refresh() {
    if (!_ready || !_on || _waiting || _shown == _teeth.text()) {
        _timer->stop();
        return;
    }
    _waiting = true;
    _asked = _teeth.text();
    refreshLabels();
    emit previewWanted(_asked);
}

void HeadTeethWidget::showMouth(const QJsonObject& answer) {
    _waiting = false;
    _shown = _asked;
    _closed = answer.value("closed").toInt(-1);
    _open = answer.value("open").toInt(-1);
    const QJsonArray pictures = answer.value("pictures").toArray();
    for (int n = 0; n < _pictures.size() && n < pictures.size(); ++n) {
        const QJsonObject p = pictures.at(n).toObject();
        QPixmap onDark(PICTURE_W, PICTURE_H);
        onDark.fill(QColor(30, 30, 30));
        QPainter(&onDark).drawImage(0, 0, QImage(p.value("png").toString()));
        _pictures[n]->setPixmap(onDark);
        _names[n]->setText(p.value("name").toString());
    }
    refreshLabels();
    if (isVisible()) {
        refresh(); // moved on while these were drawn
    }
}

void HeadTeethWidget::showProblem(const QString& problem) {
    _waiting = false;
    _shown = _asked; // asked again when a slider or a dot is moved, not over and over
    _closed = _open = -1;
    refreshLabels();
    _stateLabel->setStyleSheet(ui::theme::styles::statusError());
    _stateLabel->setText("The mouth could not be drawn.\n" + problem.section('\n', -1).trimmed());
}

void HeadTeethWidget::refreshLabels() {
    _backLabel->setText(QString::number(qRound(_teeth.back * 1000.0)));
    _showLabel->setText(QString("%1%").arg(qRound(_teeth.show * 100.0)));
    for (QWidget* w : std::initializer_list<QWidget*>{ _backSlider, _showSlider, _resetButton }) {
        w->setEnabled(_ready && _on);
    }
    QString style = ui::theme::styles::statusInfo(), text;
    if (!_ready) {
        text.clear();
    } else if (!_on) {
        text = "No teeth are made for this head: it has its own, or none.";
    } else if (_waiting) {
        text = "Drawing its mouth...";
    } else if (_shown != _teeth.text() || _closed < 0) {
        text.clear();
    } else if (_closed > 0) {
        style = ui::theme::styles::statusError();
        text = QString("Its teeth come through its closed lips (%1 of the game's pixels): move them back. If its mouth is cut "
                       "in the wrong place here, its dots in the Face tab are.")
                   .arg(_closed);
    } else {
        style = ui::theme::styles::statusSuccess();
        text = _open > 0 ? "With its lips closed none of its teeth show. If its mouth is cut in the wrong place here, its dots "
                           "in the Face tab are."
                         : "None of its teeth show, closed or open.";
    }
    _stateLabel->setStyleSheet(style);
    _stateLabel->setText(text);
}

} // namespace geck
