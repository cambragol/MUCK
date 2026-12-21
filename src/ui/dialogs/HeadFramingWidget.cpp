#include "HeadFramingWidget.h"

#include "ui/theme/ThemeManager.h"

#include <QComboBox>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QKeyEvent>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSlider>
#include <QVBoxLayout>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>

namespace geck {

using namespace ui::constants;

namespace {

    constexpr int WIN_W = 388; ///< the head's window (game_dialog.cc), at (126, 14) on the screen
    constexpr int WIN_H = 200;
    constexpr int WIN_X = 126;
    constexpr int WIN_Y = 14;
    constexpr QRect SHOWN{ 96, 0, 448, 232 }; ///< the part of the 640 x 480 screen shown: the window and its frame
    constexpr double ZOOM = 1.25;
    constexpr double SIZE_LEAST = 0.4;
    constexpr double SIZE_MOST = 2.5;
    constexpr double WHEEL_STEP = 1.03;
    constexpr double CHIN_LOWEST = 0.88; ///< Fit keeps the chin above this: the mouth has to be seen talking
    constexpr double BELOW_CHIN = 0.02;  ///< an edge counts as the model's cut from this far below the chin
    constexpr double FIT_MARGIN = 2.0;   ///< Fit puts the edge this many rows below the window's foot
    constexpr int SPECK = 4;             ///< fewer columns than this together are a stray point, not a cut

} // namespace

QString HeadFraming::text() const {
    return QString("%1,%2,%3").arg(top, 0, 'f', 4).arg(chin, 0, 'f', 4).arg(x, 0, 'f', 4);
}

bool HeadFraming::read(const QJsonObject& json, HeadFraming& out) {
    if (!json.value("top").isDouble() || !json.value("chin").isDouble()) {
        return false;
    }
    out.top = json.value("top").toDouble();
    out.chin = json.value("chin").toDouble();
    out.x = json.value("x").toDouble();
    return out.chin > out.top;
}

/// The window drawn, and the head dragged and sized in it.
class HeadFramingWidget::Canvas : public QWidget {
public:
    explicit Canvas(HeadFramingWidget* owner)
        : QWidget(owner)
        , _owner(owner) {
        setObjectName("framingCanvas");
        setFixedSize(static_cast<int>(SHOWN.width() * ZOOM), static_cast<int>(SHOWN.height() * ZOOM));
        setFocusPolicy(Qt::StrongFocus);
        setCursor(Qt::OpenHandCursor);
    }

protected:
    void paintEvent(QPaintEvent* /*event*/) override {
        QPainter p(this);
        p.fillRect(rect(), QColor(20, 18, 16));
        p.scale(ZOOM, ZOOM);
        p.translate(-SHOWN.x(), -SHOWN.y());
        p.setRenderHint(QPainter::SmoothPixmapTransform);
        if (!_owner->_screen.isNull()) {
            p.drawImage(0, 0, _owner->_screen);
        }
        p.translate(WIN_X, WIN_Y);
        p.setClipRect(0, 0, WIN_W, WIN_H);
        p.drawImage(0, 0, _owner->window());
        if (!_owner->hasStill()) {
            return;
        }
        // where the model was cut off and it shows
        p.setPen(QPen(QColor(255, 40, 40), 2.0));
        const auto rows = _owner->cutRows(_owner->_framing);
        for (int x = 1; x < rows.size(); ++x) {
            if (rows[x] >= 0.0 && rows[x - 1] >= 0.0) {
                p.drawLine(QPointF(x - 0.5, rows[x - 1]), QPointF(x + 0.5, rows[x]));
            }
        }
    }

    void mousePressEvent(QMouseEvent* event) override {
        if (event->button() == Qt::LeftButton && _owner->hasStill()) {
            _at = event->position();
            _dragging = true;
            setCursor(Qt::ClosedHandCursor);
        }
    }

    void mouseMoveEvent(QMouseEvent* event) override {
        if (_dragging) {
            const QPointF by = event->position() - _at;
            _at = event->position();
            _owner->moveBy(by.x() / ZOOM, by.y() / ZOOM);
        }
    }

    void mouseReleaseEvent(QMouseEvent* event) override {
        if (event->button() == Qt::LeftButton) {
            _dragging = false;
            setCursor(Qt::OpenHandCursor);
        }
    }

    void wheelEvent(QWheelEvent* event) override {
        if (_owner->hasStill() && event->angleDelta().y() != 0) {
            _owner->sizeTo(_owner->_framing.size() * std::pow(WHEEL_STEP, event->angleDelta().y() / 120.0));
        }
        event->accept();
    }

    void keyPressEvent(QKeyEvent* event) override {
        switch (event->key()) {
            case Qt::Key_Left:
                _owner->moveBy(-1, 0);
                break;
            case Qt::Key_Right:
                _owner->moveBy(1, 0);
                break;
            case Qt::Key_Up:
                _owner->moveBy(0, -1);
                break;
            case Qt::Key_Down:
                _owner->moveBy(0, 1);
                break;
            default:
                QWidget::keyPressEvent(event);
        }
    }

private:
    HeadFramingWidget* _owner;
    QPointF _at;
    bool _dragging = false;
};

HeadFramingWidget::HeadFramingWidget(QWidget* parent)
    : QWidget(parent) {
    auto* main = new QVBoxLayout(this);
    main->setContentsMargins(0, 0, 0, 0);
    main->setSpacing(ui::theme::spacing::NORMAL);
    _canvas = new Canvas(this);
    main->addWidget(_canvas, 0, Qt::AlignHCenter);

    auto* grid = new QGridLayout();
    const auto slider = [&](int row, const QString& title, const char* name, int lo, int hi, QLabel*& label) {
        grid->addWidget(new QLabel(title), row, 0);
        auto* s = new QSlider(Qt::Horizontal);
        s->setObjectName(name);
        s->setRange(lo, hi);
        grid->addWidget(s, row, 1);
        label = new QLabel();
        label->setMinimumWidth(64);
        grid->addWidget(label, row, 2);
        return s;
    };
    _sizeSlider = slider(0, "Size:", "headSizeSlider", static_cast<int>(SIZE_LEAST * 100), static_cast<int>(SIZE_MOST * 100), _sizeLabel);
    _sizeSlider->setToolTip("How large the head is: 100% is the size of Fallout 2's own heads");
    _upSlider = slider(1, "Up and down:", "headUpSlider", -WIN_H, WIN_H, _upLabel);
    _upSlider->setToolTip("How far up or down it is moved, in the game's pixels");
    _acrossSlider = slider(2, "Left and right:", "headAcrossSlider", -WIN_W / 2, WIN_W / 2, _acrossLabel);
    _acrossSlider->setToolTip("How far it is moved to the side, in the game's pixels: at 0 the middle of its eyes is in the window's middle");
    main->addLayout(grid);

    auto* row = new QHBoxLayout();
    _fitButton = new QPushButton("Fit");
    _fitButton->setObjectName("fitButton");
    _fitButton->setToolTip("The smallest size, from Fallout 2's own heads' up, at which the model's cut edge doesn't show");
    row->addWidget(_fitButton);
    _gameButton = new QPushButton("Fallout 2's Size");
    _gameButton->setObjectName("gameSizeButton");
    _gameButton->setToolTip("The size of Fallout 2's own heads: the crown at the window's top, the chin two thirds down");
    row->addWidget(_gameButton);
    row->addStretch();
    row->addWidget(new QLabel("Backdrop:"));
    _backdropCombo = new QComboBox();
    _backdropCombo->setObjectName("framingBackdropCombo");
    _backdropCombo->setToolTip("What is behind the head here. In the game it is the conversation's own backdrop");
    row->addWidget(_backdropCombo);
    main->addLayout(row);

    _stateLabel = new QLabel();
    _stateLabel->setObjectName("framingState");
    _stateLabel->setWordWrap(true);
    main->addWidget(_stateLabel);

    connect(_sizeSlider, &QSlider::valueChanged, this, [this](int v) {
        if (!_setting) {
            sizeTo(v / 100.0);
        }
    });
    connect(_upSlider, &QSlider::valueChanged, this, [this](int v) {
        if (!_setting) {
            moveBy(0, (HeadFraming::GAME_TOP - _framing.top) * WIN_H - v);
        }
    });
    connect(_acrossSlider, &QSlider::valueChanged, this, [this](int v) {
        if (!_setting) {
            moveBy(v - _framing.x * WIN_H, 0);
        }
    });
    connect(_fitButton, &QPushButton::clicked, this, &HeadFramingWidget::fit);
    connect(_gameButton, &QPushButton::clicked, this, &HeadFramingWidget::useGameSize);
    connect(_backdropCombo, &QComboBox::activated, this,
        [this]() { emit backdropChosen(_backdropCombo->currentData().toInt()); });
    refresh();
}

// ---------------------------------------------------------------- what it shows

void HeadFramingWidget::setScreen(const QImage& screen) {
    _screen = screen;
    _canvas->update();
}

void HeadFramingWidget::setBackdrops(const QList<QPair<int, QString>>& names, int current) {
    const QSignalBlocker quiet(_backdropCombo);
    _backdropCombo->clear();
    for (const auto& [index, name] : names) {
        _backdropCombo->addItem(QString("%1  %2").arg(index).arg(name), index);
    }
    _backdropCombo->setCurrentIndex(_backdropCombo->findData(current));
}

void HeadFramingWidget::setBackdrop(const QImage& backdrop) {
    _backdrop = backdrop;
    _canvas->update();
}

void HeadFramingWidget::setStill(const QImage& still, const QJsonObject& info) {
    _still = still.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    _px = std::max(1.0, info.value("px").toDouble(1.0));
    _x0 = info.value("x0").toDouble();
    _y0 = info.value("y0").toDouble();
    _stillTop = info.value("top").toDouble(HeadFraming::GAME_TOP);
    _stillChin = std::max(_stillTop + 0.05, info.value("chin").toDouble(HeadFraming::GAME_TOP + HeadFraming::GAME_SPAN));
    _dotTop = _stillTop;
    _dotChin = _stillChin;
    _dotMiddle = 0.0;
    _lowest.fill(-1, _still.width());
    for (int y = _still.height() - 1; y >= 0; --y) {
        const auto* line = reinterpret_cast<const QRgb*>(_still.constScanLine(y));
        for (int x = 0; x < _still.width(); ++x) {
            if (_lowest[x] < 0 && qAlpha(line[x]) >= 128) {
                _lowest[x] = y;
            }
        }
    }
    refresh();
}

void HeadFramingWidget::clear() {
    _still = QImage();
    _lowest.clear();
    _framing = HeadFraming();
    _fitted = true;
    refresh();
}

void HeadFramingWidget::setDots(double crown, double chin, double middle) {
    if (chin - crown < 0.05) {
        return; // the dots are the wrong way round: Test says so
    }
    _dotTop = crown;
    _dotChin = chin;
    _dotMiddle = middle;
    if (_fitted && hasStill()) {
        _framing = fitted();
    }
    refresh();
}

QRectF HeadFramingWidget::headRect(const HeadFraming& f) const {
    const double zoom = (f.chin - f.top) / (_dotChin - _dotTop);
    const double scale = WIN_H * zoom / _px; // window pixels to a still's
    return { WIN_W / 2.0 + WIN_H * (f.x - _dotMiddle * zoom) - _x0 * scale, WIN_H * (f.top - _dotTop * zoom) - _y0 * scale,
        _still.width() * scale, _still.height() * scale };
}

QVector<double> HeadFramingWidget::cutRows(const HeadFraming& f, double near) const {
    QVector<double> rows(WIN_W, -1.0);
    if (!hasStill()) {
        return rows;
    }
    const QRectF at = headRect(f);
    const double scale = at.width() / _still.width();
    const double chinRow = WIN_H * (f.chin + BELOW_CHIN);
    for (int x = 0; x < WIN_W; ++x) {
        const int column = static_cast<int>(std::floor((x + 0.5 - at.x()) / scale));
        if (column < 0 || column >= _lowest.size() || _lowest[column] < 0) {
            continue;
        }
        const double row = at.y() + (_lowest[column] + 1) * scale;
        if (row > chinRow && row < WIN_H - 0.5 + near) {
            rows[x] = std::max(0.0, row);
        }
    }
    for (int x = 0; x < WIN_W;) { // a few columns by themselves are a strand of hair or a spike's tip
        int end = x;
        while (end < WIN_W && rows[end] >= 0.0) {
            ++end;
        }
        if (end > x && end - x < SPECK) {
            std::fill(rows.begin() + x, rows.begin() + end, -1.0);
        }
        x = end + 1;
    }
    return rows;
}

int HeadFramingWidget::cutColumns() const {
    const auto rows = cutRows(_framing);
    return static_cast<int>(std::count_if(rows.begin(), rows.end(), [](double r) { return r >= 0.0; }));
}

QString HeadFramingWidget::problem() const {
    if (!hasStill()) {
        return {};
    }
    if (_framing.chin > 0.97) {
        return "Its chin is below the window: its mouth couldn't be seen talking.";
    }
    if (const int cut = cutColumns(); cut > 0) {
        return _fitted ? QString("This model ends too soon below its chin to hide its cut edge (red) at a size that fits the "
                                 "window. Move it down until the red is gone, or use a model with more of its shoulders.")
                       : QString("The model's cut edge shows where it is red. Make the head larger or move it down, or press Fit.");
    }
    return {};
}

QImage HeadFramingWidget::window() const {
    QImage out(WIN_W, WIN_H, QImage::Format_ARGB32_Premultiplied);
    out.fill(QColor(30, 30, 30));
    QPainter p(&out);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    if (!_backdrop.isNull()) {
        p.drawImage(0, 0, _backdrop);
    }
    if (hasStill()) {
        // made smaller first in whole, so no pixel of it is skipped
        const QRectF at = headRect(_framing);
        const QSize size(std::max(1, qRound(at.width())), std::max(1, qRound(at.height())));
        if (size.width() <= 4 * WIN_W && size.height() <= 8 * WIN_H) {
            p.drawImage(at.topLeft(), _still.scaled(size, Qt::IgnoreAspectRatio, Qt::SmoothTransformation));
        } else {
            p.drawImage(at, _still);
        }
    }
    return out;
}

// ---------------------------------------------------------------- its size and place

HeadFraming HeadFramingWidget::fitted() const {
    const auto clean = [this](const HeadFraming& f) {
        const auto rows = cutRows(f, FIT_MARGIN);
        return std::none_of(rows.begin(), rows.end(), [](double r) { return r >= 0.0; });
    };
    HeadFraming f;
    const double most = (CHIN_LOWEST - HeadFraming::GAME_TOP) / HeadFraming::GAME_SPAN;
    for (double size = 1.0; size <= most; size += 0.01) {
        f.chin = f.top + HeadFraming::GAME_SPAN * size;
        if (clean(f)) {
            return f;
        }
    }
    // at the largest it can be with its mouth in the window, moved down as far as its chin allows
    for (HeadFraming low = f; low.chin <= 0.95; low.top += 0.005, low.chin += 0.005) {
        if (clean(low)) {
            return low;
        }
    }
    return f;
}

void HeadFramingWidget::changed(bool fitted) {
    _fitted = fitted;
    refresh();
    emit framingChanged();
}

void HeadFramingWidget::setFraming(const HeadFraming& framing) {
    _framing = framing;
    _fitted = false;
    refresh();
}

void HeadFramingWidget::fit() {
    if (hasStill()) {
        _framing = fitted();
        changed(true);
    }
}

void HeadFramingWidget::useGameSize() {
    if (hasStill()) {
        _framing = HeadFraming();
        changed(false);
    }
}

void HeadFramingWidget::sizeTo(double size) {
    // about its crown, so a head made larger to hide its cut edge keeps its hair in the window
    _framing.chin = _framing.top + HeadFraming::GAME_SPAN * std::clamp(size, SIZE_LEAST, SIZE_MOST);
    changed(false);
}

void HeadFramingWidget::moveBy(double columns, double rows) {
    if (!hasStill()) {
        return;
    }
    const double down = std::clamp(_framing.top + rows / WIN_H, HeadFraming::GAME_TOP - 1.0, HeadFraming::GAME_TOP + 1.0) - _framing.top;
    _framing.top += down;
    _framing.chin += down;
    _framing.x = std::clamp(_framing.x + columns / WIN_H, -WIN_W / 2.0 / WIN_H, WIN_W / 2.0 / WIN_H);
    changed(false);
}

void HeadFramingWidget::refresh() {
    _setting = true;
    const int up = qRound((HeadFraming::GAME_TOP - _framing.top) * WIN_H);
    const int across = qRound(_framing.x * WIN_H);
    _sizeSlider->setValue(qRound(_framing.size() * 100));
    _upSlider->setValue(up);
    _acrossSlider->setValue(across);
    _setting = false;
    _sizeLabel->setText(QString("%1%").arg(qRound(_framing.size() * 100)));
    _upLabel->setText(up == 0 ? QString("0") : QString("%1 %2").arg(std::abs(up)).arg(up > 0 ? "up" : "down"));
    _acrossLabel->setText(across == 0 ? QString("0") : QString("%1 %2").arg(std::abs(across)).arg(across > 0 ? "right" : "left"));
    for (QWidget* w : std::initializer_list<QWidget*>{ _sizeSlider, _upSlider, _acrossSlider, _fitButton, _gameButton, _canvas }) {
        w->setEnabled(hasStill());
    }
    const QString wrong = problem();
    _stateLabel->setStyleSheet(wrong.isEmpty() ? ui::theme::styles::statusSuccess() : ui::theme::styles::statusError());
    _stateLabel->setText(!hasStill() ? QString() : (wrong.isEmpty() ? QString("No cut edge of the model shows.") : wrong));
    _canvas->update();
}

} // namespace geck
