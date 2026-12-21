#include "HeadLookWidget.h"

#include "ui/theme/ThemeManager.h"

#include <QColorDialog>
#include <QComboBox>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QIcon>
#include <QJsonArray>
#include <QLabel>
#include <QPainter>
#include <QPixmap>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSlider>
#include <QTimer>
#include <QVBoxLayout>

namespace geck {

using namespace ui::constants;

namespace {

    constexpr int PICTURE_W = 276; ///< head_view.py's sizes
    constexpr int FACE_H = 330;
    constexpr int EYES_H = 106;
    constexpr int GAME_H = 200;
    constexpr int SETTLE_MS = 500; ///< the pictures are asked for once a setting has stood still this long
    constexpr int SWATCH = 14;

    struct EyeColour {
        const char* name;
        QColor colour;
    };

    /// The first is the head's own; the green is Arren's, the colour the first clay head was given.
    const QList<EyeColour>& eyeColours() {
        static const QList<EyeColour> colours{ { "As its model has them", QColor() }, { "Green", QColor(51, 84, 38) },
            { "Blue", QColor(64, 107, 158) }, { "Grey", QColor(104, 112, 116) }, { "Hazel", QColor(96, 74, 32) },
            { "Brown", QColor(77, 43, 20) }, { "Amber", QColor(140, 88, 26) } };
        return colours;
    }

    QIcon swatch(const QColor& colour) {
        QPixmap pixmap(SWATCH, SWATCH);
        pixmap.fill(colour);
        return QIcon(pixmap);
    }

    /// A level's name: the levels were settled at none, a third, two thirds and full.
    QString clayName(int percent) {
        if (percent == 0) {
            return "None";
        }
        if (percent < 50) {
            return "Very subtle";
        }
        return percent < 84 ? "Subtle" : "Rough";
    }

} // namespace

QStringList HeadLook::arguments() const {
    // both are always said: "own" and 0 put a head back as its model has it
    return { QString("--clay=%1").arg(clay, 0, 'f', 2),
        QString("--eyes=%1").arg(eyes.isValid() ? QString("%1,%2,%3").arg(eyes.red()).arg(eyes.green()).arg(eyes.blue()) : "own") };
}

HeadLook HeadLook::read(const QJsonValue& json) {
    const QJsonObject o = json.toObject();
    HeadLook out;
    out.clay = o.value("clay").toDouble(0.0);
    if (const QJsonArray c = o.value("eyes").toArray(); c.size() == 3) {
        const auto part = [&](int n) { return qBound(0, qRound(255.0 * c.at(n).toDouble()), 255); };
        out.eyes = QColor(part(0), part(1), part(2));
    }
    return out;
}

HeadLookWidget::HeadLookWidget(QWidget* parent)
    : QWidget(parent) {
    auto* main = new QVBoxLayout(this);
    main->setContentsMargins(0, 0, 0, 0);
    main->setSpacing(ui::theme::spacing::NORMAL);
    const auto picture = [](const char* name, int height) {
        auto* label = new QLabel();
        label->setObjectName(name);
        label->setFixedSize(PICTURE_W, height);
        label->setAlignment(Qt::AlignCenter);
        label->setStyleSheet("QLabel { background: #1e1e1e; color: #ddd; }");
        return label;
    };
    auto* pictures = new QHBoxLayout();
    pictures->setSpacing(ui::theme::spacing::TIGHT);
    _facePicture = picture("lookFace", FACE_H);
    pictures->addWidget(_facePicture, 0, Qt::AlignTop);
    auto* side = new QVBoxLayout();
    side->setSpacing(ui::theme::spacing::TIGHT);
    _eyesPicture = picture("lookEyes", EYES_H);
    _gamePicture = picture("lookGame", GAME_H);
    _gamePicture->setToolTip("The head at the game's own size and in its colours");
    side->addWidget(_eyesPicture);
    side->addWidget(new QLabel("In the game:"));
    side->addWidget(_gamePicture);
    side->addStretch();
    pictures->addLayout(side);
    pictures->addStretch();
    main->addLayout(pictures);

    auto* grid = new QGridLayout();
    grid->addWidget(new QLabel("Clay:"), 0, 0);
    grid->addWidget(new QLabel("None"), 0, 1);
    _claySlider = new QSlider(Qt::Horizontal);
    _claySlider->setObjectName("claySlider");
    _claySlider->setRange(0, 100);
    _claySlider->setPageStep(33);
    _claySlider->setTickInterval(33);
    _claySlider->setTickPosition(QSlider::TicksBelow);
    _claySlider->setToolTip("How much its skin looks like the painted clay Fallout's own heads were modelled in, with their hard "
                            "lamp. Its hair, clothes, glasses and eyes stay as they are");
    grid->addWidget(_claySlider, 0, 2);
    grid->addWidget(new QLabel("Rough"), 0, 3);
    _clayLabel = new QLabel();
    _clayLabel->setObjectName("clayLabel");
    _clayLabel->setMinimumWidth(96);
    _clayLabel->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    grid->addWidget(_clayLabel, 0, 4);
    grid->addWidget(new QLabel("Eyes:"), 1, 0);
    _eyesCombo = new QComboBox();
    _eyesCombo->setObjectName("eyesCombo");
    _eyesCombo->setIconSize(QSize(SWATCH, SWATCH));
    for (const EyeColour& c : eyeColours()) {
        if (c.colour.isValid()) {
            _eyesCombo->addItem(swatch(c.colour), c.name, c.colour);
        } else {
            _eyesCombo->addItem(c.name, c.colour);
        }
    }
    _eyesCombo->addItem("Another colour...");
    _eyesCombo->setToolTip("The colour of its irises");
    grid->addWidget(_eyesCombo, 1, 1, 1, 3);
    main->addLayout(grid);

    auto* row = new QHBoxLayout();
    _stateLabel = new QLabel();
    _stateLabel->setObjectName("lookState");
    _stateLabel->setWordWrap(true);
    row->addWidget(_stateLabel, 1);
    _resetButton = new QPushButton("Reset");
    _resetButton->setObjectName("lookResetButton");
    _resetButton->setToolTip("No clay, and the eyes its model has");
    row->addWidget(_resetButton);
    main->addLayout(row);

    _timer = new QTimer(this);
    _timer->setSingleShot(true);
    _timer->setInterval(SETTLE_MS);
    connect(_timer, &QTimer::timeout, this, &HeadLookWidget::refresh);
    connect(_claySlider, &QSlider::valueChanged, this, &HeadLookWidget::clayMoved);
    connect(_eyesCombo, &QComboBox::activated, this, &HeadLookWidget::eyesPicked);
    connect(_resetButton, &QPushButton::clicked, this, [this]() {
        setLook(HeadLook());
        emit lookChanged();
        refresh();
    });
    setLook(HeadLook());
    setReady(false);
}

void HeadLookWidget::clayMoved(int percent) {
    if (_setting) {
        return;
    }
    _look.clay = percent / 100.0;
    changed();
}

void HeadLookWidget::eyesPicked(int index) {
    if (index < eyeColours().size()) {
        _look.eyes = eyeColours().at(index).colour;
    } else if (index == _eyesCombo->count() - 1) {
        const QColor picked = QColorDialog::getColor(_look.eyes.isValid() ? _look.eyes : QColor(51, 84, 38), this, "Its Eyes' Colour");
        if (!picked.isValid()) {
            showEyes(); // nothing picked: the list goes back to what it was on
            return;
        }
        _look.eyes = picked;
    }
    showEyes();
    changed();
}

void HeadLookWidget::changed() {
    refreshLabels();
    emit lookChanged();
    _timer->start();
}

/// The list on the eyes' colour, one of the user's own standing before "Another colour...".
void HeadLookWidget::showEyes() {
    const QSignalBlocker block(_eyesCombo);
    const int own = static_cast<int>(eyeColours().size());
    while (_eyesCombo->count() > own + 1) {
        _eyesCombo->removeItem(own);
    }
    for (int n = 0; n < own; ++n) {
        const QColor& c = eyeColours().at(n).colour;
        if (c.isValid() == _look.eyes.isValid() && (!c.isValid() || c.rgb() == _look.eyes.rgb())) {
            _eyesCombo->setCurrentIndex(n);
            return;
        }
    }
    _eyesCombo->insertItem(own, swatch(_look.eyes), "Your own: " + _look.eyes.name(), _look.eyes);
    _eyesCombo->setCurrentIndex(own);
}

void HeadLookWidget::setLook(const HeadLook& look) {
    _look = look;
    _setting = true;
    _claySlider->setValue(qRound(look.clay * 100.0));
    _setting = false;
    showEyes();
    refreshLabels();
}

void HeadLookWidget::setReady(bool ready) {
    _ready = ready;
    if (!ready) {
        _waiting = false;
        for (QLabel* picture : { _facePicture, _eyesPicture, _gamePicture }) {
            picture->setPixmap(QPixmap());
        }
    }
    setStale();
}

void HeadLookWidget::setStale() {
    _shown.clear();
    _asked.clear(); // pictures being drawn now are of the face as it was
    _drawn = false;
    _lost.clear();
    refreshLabels();
}

void HeadLookWidget::refresh() {
    if (!_ready || _waiting || _shown == _look.text()) {
        _timer->stop();
        return;
    }
    _waiting = true;
    _asked = _look.text();
    refreshLabels();
    emit previewWanted(_look.arguments());
}

void HeadLookWidget::showLook(const QJsonObject& answer) {
    _waiting = false;
    _shown = _asked;
    _drawn = !_asked.isEmpty();
    _lost.clear();
    for (const auto& side : answer.value("eyes_lost").toArray()) {
        _lost << side.toString();
    }
    const auto show = [&](QLabel* label, const QString& name) {
        QPixmap onDark(label->size());
        onDark.fill(QColor(30, 30, 30));
        if (const QImage picture(answer.value(name).toString()); !picture.isNull()) {
            // the game's window is wider than its place here: its middle is shown
            QPainter(&onDark).drawImage((label->width() - picture.width()) / 2, 0, picture);
        }
        label->setPixmap(onDark);
    };
    show(_facePicture, "face");
    show(_eyesPicture, "eyes");
    show(_gamePicture, "game");
    refreshLabels();
    if (isVisible()) {
        refresh(); // moved on while these were drawn
    }
}

void HeadLookWidget::showProblem(const QString& problem) {
    _waiting = false;
    _shown = _asked; // asked again when a setting or a dot is moved, not over and over
    _drawn = false;
    refreshLabels();
    _stateLabel->setStyleSheet(ui::theme::styles::statusError());
    _stateLabel->setText("The head could not be drawn.\n" + problem.section('\n', -1).trimmed());
}

void HeadLookWidget::refreshLabels() {
    const int percent = qRound(_look.clay * 100.0);
    _clayLabel->setText(percent == 0 ? clayName(0) : QString("%1 (%2)").arg(clayName(percent)).arg(percent));
    for (QWidget* w : std::initializer_list<QWidget*>{ _claySlider, _eyesCombo, _resetButton }) {
        w->setEnabled(_ready);
    }
    QString style = ui::theme::styles::statusInfo(), text;
    if (_ready && _waiting) {
        text = "Drawing it...";
    } else if (_ready && !_lost.isEmpty() && _shown == _look.text()) {
        style = ui::theme::styles::statusError();
        text = QString("No iris was found in its %1, so the colour is not on it: put the pupils' dots in the Face tab on its "
                       "pupils. (An eye that is covered has none.)")
                   .arg(_lost.size() > 1 ? QString("eyes") : _lost.first() + " eye");
    }
    _stateLabel->setStyleSheet(style);
    _stateLabel->setText(text);
}

} // namespace geck
