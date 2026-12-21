#include "HeadMoveWidget.h"

#include "ui/theme/ThemeManager.h"

#include <QCheckBox>
#include <QComboBox>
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

    constexpr int PICTURE_W = 184; ///< head_moves.py's sizes
    constexpr int PICTURE_H = 220;
    constexpr int COLUMNS = 3;
    constexpr int PICTURES = 6;
    constexpr int SETTLE_MS = 500; ///< the pictures are asked for once a setting has stood still this long
    constexpr int OPEN_LEAST = 30;
    constexpr int OPEN_MOST = 120;

} // namespace

QStringList HeadMove::arguments() const {
    return { QString("--glasses=%1").arg(glasses ? "yes" : "no"), QString("--covered=%1").arg(covered.isEmpty() ? "none" : covered),
        QString("--eyeballs=%1").arg(balls ? "yes" : "no"), QString("--open=%1").arg(open, 0, 'f', 2) };
}

HeadMove HeadMove::read(const QJsonValue& json) {
    const QJsonObject o = json.toObject();
    HeadMove out;
    out.glasses = o.value("glasses").toBool(false);
    out.covered = o.value("covered").toString();
    out.balls = o.value("balls").toBool(true);
    out.open = o.value("open").toDouble(OPEN);
    return out;
}

HeadMoveWidget::HeadMoveWidget(QWidget* parent)
    : QWidget(parent) {
    auto* main = new QVBoxLayout(this);
    main->setContentsMargins(0, 0, 0, 0);
    main->setSpacing(ui::theme::spacing::NORMAL);

    auto* wornRow = new QHBoxLayout();
    _glassesCheck = new QCheckBox("It wears glasses");
    _glassesCheck->setObjectName("glassesCheck");
    _glassesCheck->setToolTip("The glasses keep their shape and stay on its nose, and its face moves behind them. They are found by "
                              "how they stand out from the face about its eyes, so the pupils' dots have to be on its pupils");
    wornRow->addWidget(_glassesCheck);
    wornRow->addSpacing(ui::theme::spacing::LOOSE);
    wornRow->addWidget(new QLabel("Eye patch:"));
    _coveredCombo = new QComboBox();
    _coveredCombo->setObjectName("coveredCombo");
    _coveredCombo->addItem("None", QString());
    _coveredCombo->addItem("Over its right eye (on your left)", "right");
    _coveredCombo->addItem("Over its left eye (on your right)", "left");
    _coveredCombo->setToolTip("The patch and its straps hold still, and the eye under it never blinks or glances");
    wornRow->addWidget(_coveredCombo);
    wornRow->addStretch();
    main->addLayout(wornRow);

    auto* grid = new QGridLayout();
    grid->setSpacing(ui::theme::spacing::TIGHT);
    for (int n = 0; n < PICTURES; ++n) {
        auto* cell = new QVBoxLayout();
        cell->setSpacing(0);
        auto* picture = new QLabel();
        picture->setObjectName(QString("move%1").arg(n));
        picture->setFixedSize(PICTURE_W, PICTURE_H);
        picture->setAlignment(Qt::AlignCenter);
        picture->setStyleSheet("QLabel { background: #1e1e1e; color: #ddd; }");
        auto* name = new QLabel(" ");
        name->setObjectName(QString("moveName%1").arg(n));
        cell->addWidget(picture);
        cell->addWidget(name);
        grid->addLayout(cell, n / COLUMNS, n % COLUMNS);
        _pictures.append(picture);
        _names.append(name);
    }
    grid->setColumnStretch(COLUMNS, 1);
    main->addLayout(grid);

    auto* row = new QHBoxLayout();
    row->addWidget(new QLabel("Its mouth opens:"));
    row->addWidget(new QLabel("A little"));
    _openSlider = new QSlider(Qt::Horizontal);
    _openSlider->setObjectName("openSlider");
    _openSlider->setRange(OPEN_LEAST, OPEN_MOST);
    _openSlider->setPageStep(10);
    _openSlider->setToolTip("How far its jaw drops as it speaks");
    row->addWidget(_openSlider, 1);
    row->addWidget(new QLabel("Wide"));
    _openLabel = new QLabel();
    _openLabel->setObjectName("openLabel");
    _openLabel->setMinimumWidth(30);
    _openLabel->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    row->addWidget(_openLabel);
    main->addLayout(row);

    auto* last = new QHBoxLayout();
    _ballsCheck = new QCheckBox("Eyes that turn");
    _ballsCheck->setObjectName("ballsCheck");
    _ballsCheck->setToolTip("Its eyes are balls of their own behind lids that shut. Without it they slide over the face as they are "
                            "painted on the model, for a model this goes wrong on");
    last->addWidget(_ballsCheck);
    _stateLabel = new QLabel();
    _stateLabel->setObjectName("moveState");
    _stateLabel->setWordWrap(true);
    last->addWidget(_stateLabel, 1);
    _resetButton = new QPushButton("Reset");
    _resetButton->setObjectName("moveResetButton");
    _resetButton->setToolTip("No glasses, no patch, and the mouth and eyes as they come");
    last->addWidget(_resetButton);
    main->addLayout(last);

    _timer = new QTimer(this);
    _timer->setSingleShot(true);
    _timer->setInterval(SETTLE_MS);
    connect(_timer, &QTimer::timeout, this, &HeadMoveWidget::refresh);
    connect(_glassesCheck, &QCheckBox::toggled, this, [this](bool on) {
        _move.glasses = on;
        changed();
    });
    connect(_coveredCombo, &QComboBox::currentIndexChanged, this, [this](int index) {
        _move.covered = _coveredCombo->itemData(index).toString();
        changed();
    });
    connect(_ballsCheck, &QCheckBox::toggled, this, [this](bool on) {
        _move.balls = on;
        changed();
    });
    connect(_openSlider, &QSlider::valueChanged, this, [this](int percent) {
        _move.open = percent / 100.0;
        changed();
    });
    connect(_resetButton, &QPushButton::clicked, this, [this]() {
        setMove(HeadMove());
        emit moveChanged();
        refresh();
    });
    setMove(HeadMove());
    setReady(false);
}

void HeadMoveWidget::changed() {
    if (_setting) {
        return;
    }
    refreshLabels();
    emit moveChanged();
    _timer->start();
}

void HeadMoveWidget::setMove(const HeadMove& move) {
    _move = move;
    _setting = true;
    _glassesCheck->setChecked(move.glasses);
    _coveredCombo->setCurrentIndex(qMax(0, _coveredCombo->findData(move.covered)));
    _ballsCheck->setChecked(move.balls);
    _openSlider->setValue(qRound(move.open * 100.0));
    _setting = false;
    refreshLabels();
}

void HeadMoveWidget::setReady(bool ready) {
    _ready = ready;
    if (!ready) {
        _waiting = false;
        for (int n = 0; n < PICTURES; ++n) {
            _pictures.at(n)->setPixmap(QPixmap());
            _names.at(n)->setText(" ");
        }
    }
    setStale();
}

void HeadMoveWidget::setStale() {
    _shown.clear();
    _asked.clear(); // pictures being drawn now are of the face as it was
    _drawn = false;
    _held = 0;
    _plain.clear();
    refreshLabels();
}

void HeadMoveWidget::refresh() {
    if (!_ready || _waiting || _shown == _move.text()) {
        _timer->stop();
        return;
    }
    _waiting = true;
    _asked = _move.text();
    refreshLabels();
    emit previewWanted(_move.arguments());
}

void HeadMoveWidget::showMoves(const QJsonObject& answer) {
    _waiting = false;
    _shown = _asked;
    _drawn = !_asked.isEmpty();
    _held = answer.value("held").toInt();
    _plain.clear();
    for (const auto& side : answer.value("eyes_plain").toArray()) {
        _plain << side.toString();
    }
    const auto show = [&](int cell, const QString& file, const QString& name) {
        QPixmap onDark(PICTURE_W, PICTURE_H);
        onDark.fill(QColor(30, 30, 30));
        if (const QImage picture(file); !picture.isNull()) {
            const QImage fitted = picture.width() > PICTURE_W || picture.height() > PICTURE_H
                ? picture.scaled(PICTURE_W, PICTURE_H, Qt::KeepAspectRatio, Qt::SmoothTransformation)
                : picture;
            QPainter(&onDark).drawImage((PICTURE_W - fitted.width()) / 2, (PICTURE_H - fitted.height()) / 2, fitted);
        }
        _pictures.at(cell)->setPixmap(onDark);
        _names.at(cell)->setText(name);
    };
    const QJsonArray pictures = answer.value("pictures").toArray();
    for (int n = 0; n < PICTURES && n < pictures.size(); ++n) {
        show(n, pictures.at(n).toObject().value("png").toString(), pictures.at(n).toObject().value("name").toString());
    }
    if (const QString worn = answer.value("worn").toString(); !worn.isEmpty()) {
        show(PICTURES - 1, worn, "In green: what holds still"); // in the nod's place
    }
    refreshLabels();
    if (isVisible()) {
        refresh(); // moved on while these were drawn
    }
}

void HeadMoveWidget::showProblem(const QString& problem) {
    _waiting = false;
    _shown = _asked; // asked again when a setting or a dot is moved, not over and over
    _drawn = false;
    refreshLabels();
    _stateLabel->setStyleSheet(ui::theme::styles::statusError());
    _stateLabel->setText("Its moves could not be drawn.\n" + problem.section('\n', -1).trimmed());
}

void HeadMoveWidget::refreshLabels() {
    _openLabel->setText(QString::number(qRound(_move.open * 100.0)));
    for (QWidget* w : std::initializer_list<QWidget*>{ _glassesCheck, _coveredCombo, _ballsCheck, _openSlider, _resetButton }) {
        w->setEnabled(_ready);
    }
    QString style = ui::theme::styles::statusInfo(), text;
    const bool shown = _ready && _drawn && _shown == _move.text();
    if (_ready && _waiting) {
        text = "Drawing it (some twenty seconds)...";
    } else if (shown && _move.glasses && _held == 0) {
        style = ui::theme::styles::statusError();
        text = "No glasses were found about its eyes: put the pupils' dots in the Face tab on its pupils.";
    } else if (shown && !_plain.isEmpty()) {
        text = QString("No iris was found in its %1, so it slides as it is painted: are the pupils' dots in the Face tab on its "
                       "pupils? (An eye under a patch: say so above.)")
                   .arg(_plain.size() > 1 ? QString("eyes") : _plain.first() + " eye");
    }
    _stateLabel->setStyleSheet(style);
    _stateLabel->setText(text);
}

} // namespace geck
