#include "DialogueScreenWidget.h"

#include <QContextMenuEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QFont>
#include <QFontMetrics>

#include <algorithm>

namespace geck {

namespace {

    constexpr int SCREEN_W = 640;
    constexpr int SCREEN_H = 480;
    const QRect HEAD_RECT(126, 14, 388, 200);
    // the reply box (GAME_DIALOG_REPLY_WINDOW_*) and its text (_replyRect: left 5, top 10, right 374, bottom 58)
    constexpr int REPLY_X = 135;
    constexpr int REPLY_Y = 225;
    constexpr int REPLY_LEFT = 5;
    constexpr int REPLY_TOP = 10;
    constexpr int REPLY_RIGHT = 374;
    constexpr int REPLY_BOTTOM = 58;
    // the option box (GAME_DIALOG_OPTIONS_WINDOW_*): its text from 5 to 388 across, 5 to 112 down
    // (_gdProcessUpdate), each option "N. " numbered (sfall's NumbersInDialogue) and 2 pixels apart
    constexpr int OPTIONS_X = 127;
    constexpr int OPTIONS_Y = 335;
    constexpr int OPTION_LEFT = 5;
    constexpr int OPTION_RIGHT = 388;
    constexpr int OPTION_TOP = 5;
    constexpr int OPTION_BOTTOM = 112;

} // namespace

DialogueScreenWidget::DialogueScreenWidget(QWidget* parent)
    : QWidget(parent) {
    setMouseTracking(true);
    setMinimumSize(SCREEN_W, SCREEN_H);
}

void DialogueScreenWidget::setArt(const QImage& screen, const Font& font, const QHash<QString, QColor>& colors) {
    _screen = screen.convertToFormat(QImage::Format_ARGB32);
    _font = font;
    _font.sheet = font.sheet.convertToFormat(QImage::Format_ARGB32);
    _colors = colors;
    _tinted.clear();
    layoutOptions();
    update();
}

void DialogueScreenWidget::setFallbackPreview() {
    _fallbackPreview = true;
    _font.maxHeight = 14;
    _font.lineSpacing = 3;
    _font.cellWidth = 0;
    _font.letterSpacing = 0;
    _font.wordSpacing = 8;
    _font.widths.clear();
    _colors = {
        { "text", QColor(192, 205, 174) },
        { "hover", QColor(255, 234, 160) },
        { "good", QColor(130, 178, 245) },
        { "good_hover", QColor(220, 190, 255) },
        { "bad", QColor(224, 132, 116) },
        { "bad_hover", QColor(255, 190, 170) },
    };
    layoutOptions();
    update();
}

void DialogueScreenWidget::setBackdrop(const QImage& backdrop) {
    _backdrop = backdrop;
    update();
}

void DialogueScreenWidget::setHeadFrame(const QImage& frame) {
    _head = frame;
    update();
}

void DialogueScreenWidget::setCritter(const QImage& critter) {
    _critter = critter;
    update();
}

void DialogueScreenWidget::setReply(const QString& text) {
    _reply = text;
    const int lineHeight = _font.maxHeight + _font.lineSpacing;
    const int fits = lineHeight > 0 ? (REPLY_BOTTOM - REPLY_TOP) / lineHeight : 0;
    _replyOverflow = wrap(text, REPLY_RIGHT - REPLY_LEFT).size() > fits;
    update();
}

void DialogueScreenWidget::setOptions(const QList<Option>& options) {
    _options = options;
    _hover = -1;
    layoutOptions();
    update();
}

int DialogueScreenWidget::textWidth(const QString& text) const {
    if (_font.sheet.isNull()) {
        QFont font(QStringLiteral("Courier New"), 10, QFont::Bold);
        return QFontMetrics(font).horizontalAdvance(text);
    }
    int width = 0;
    const QByteArray bytes = text.toLatin1();
    for (const char c : bytes) {
        const auto ch = static_cast<unsigned char>(c);
        const int w = ch == ' ' ? _font.wordSpacing : (ch < _font.widths.size() ? _font.widths[ch] : 0);
        width += w + _font.letterSpacing;
    }
    return width;
}

QStringList DialogueScreenWidget::wrap(const QString& text, int width) const {
    // gameDialogDrawText's word wrap (tools/dialog_fit.py): the longest run of words narrower than the box, the
    // first word always taken
    QStringList lines;
    QStringList words = text.split(' ');
    while (!words.isEmpty()) {
        if (textWidth(words.join(' ')) <= width) {
            lines << words.join(' ');
            break;
        }
        int n = 1;
        while (n < words.size() && textWidth(words.mid(0, n + 1).join(' ')) < width) {
            ++n;
        }
        lines << words.mid(0, n).join(' ');
        words = words.mid(n);
    }
    return lines;
}

void DialogueScreenWidget::layoutOptions() {
    // _gdProcessUpdate: an option whose estimated foot would pass the box's foot gets no button (sfall leaves out
    // the 2 pixels), and drawing stops at the foot
    _optionRects.clear();
    _optionLines.clear();
    _shown = 0;
    const int lineHeight = _font.maxHeight + _font.lineSpacing;
    if (lineHeight <= 0) {
        return;
    }
    const int width = OPTION_RIGHT - OPTION_LEFT;
    int top = OPTION_TOP;
    for (int i = 0; i < _options.size(); ++i) {
        const QString text = QString("%1. %2").arg(i + 1).arg(_options[i].text);
        int estimate = 0;
        for (int w = textWidth(text); w > 0; w -= width) {
            ++estimate;
        }
        if (estimate * lineHeight + top >= OPTION_BOTTOM) {
            break;
        }
        const QStringList lines = wrap(text, width);
        int shownLines = 0;
        for (int l = 0; l < lines.size() && OPTION_BOTTOM - lineHeight >= top + shownLines * lineHeight; ++l) {
            ++shownLines;
        }
        _optionRects << QRect(OPTIONS_X + OPTION_LEFT, OPTIONS_Y + top, width, shownLines * lineHeight);
        _optionLines << lines.mid(0, shownLines);
        top += shownLines * lineHeight + 2;
        ++_shown;
    }
}

const QImage& DialogueScreenWidget::tinted(const QColor& colour) const {
    const QRgb key = colour.rgb();
    auto it = _tinted.find(key);
    if (it == _tinted.end()) {
        QImage sheet = _font.sheet;
        for (int y = 0; y < sheet.height(); ++y) {
            auto* row = reinterpret_cast<QRgb*>(sheet.scanLine(y));
            for (int x = 0; x < sheet.width(); ++x) {
                row[x] = qRgba(colour.red(), colour.green(), colour.blue(), qAlpha(row[x]));
            }
        }
        it = _tinted.insert(key, sheet);
    }
    return it.value();
}

void DialogueScreenWidget::drawText(QImage& image, int x, int y, const QString& text, const QColor& colour) const {
    if (_font.sheet.isNull()) {
        QPainter painter(&image);
        QFont font(QStringLiteral("Courier New"), 10, QFont::Bold);
        painter.setFont(font);
        painter.setPen(colour);
        painter.drawText(x, y + QFontMetrics(font).ascent(), text);
        return;
    }
    const QImage& sheet = tinted(colour);
    QPainter painter(&image);
    const QByteArray bytes = text.toLatin1();
    for (const char c : bytes) {
        const auto ch = static_cast<unsigned char>(c);
        if (ch == ' ') {
            x += _font.wordSpacing + _font.letterSpacing;
            continue;
        }
        const int w = ch < _font.widths.size() ? _font.widths[ch] : 0;
        if (w > 0) {
            painter.drawImage(QPoint(x, y),
                sheet.copy((ch % 16) * _font.cellWidth, (ch / 16) * _font.maxHeight, w, _font.maxHeight));
        }
        x += w + _font.letterSpacing;
    }
}

QImage DialogueScreenWidget::render() const {
    QImage image(SCREEN_W, SCREEN_H, QImage::Format_ARGB32);
    image.fill(_fallbackPreview ? QColor(12, 16, 15) : Qt::black);
    QPainter painter(&image);
    if (_fallbackPreview) {
        painter.fillRect(QRect(12, 12, 616, 456), QColor(30, 35, 31));
        painter.setPen(QPen(QColor(115, 126, 101), 2));
        painter.drawRect(QRect(18, 18, 604, 444));
        painter.setPen(QPen(QColor(66, 79, 65), 1));
        painter.drawRect(QRect(HEAD_RECT.left() - 5, HEAD_RECT.top() - 5, HEAD_RECT.width() + 10, HEAD_RECT.height() + 10));
        painter.drawRect(QRect(REPLY_X - 8, REPLY_Y - 7, 395, 75));
        painter.drawRect(QRect(OPTIONS_X - 8, OPTIONS_Y - 7, 405, 135));
        painter.setPen(QColor(135, 154, 119));
        painter.setFont(QFont(QStringLiteral("Courier New"), 9, QFont::Bold));
        painter.drawText(QRect(28, 26, 584, 22), Qt::AlignCenter, QStringLiteral("FISSION DIALOGUE PREVIEW"));
    }
    if (!_screen.isNull()) {
        painter.drawImage(0, 0, _screen);
    }
    if (!_backdrop.isNull()) {
        painter.drawImage(HEAD_RECT.topLeft(), _backdrop);
    } else {
        painter.fillRect(HEAD_RECT, QColor(24, 22, 18));
    }
    if (!_head.isNull()) {
        painter.drawImage(HEAD_RECT.topLeft(), _head);
    } else if (!_critter.isNull()) {
        // no head: the game shows the speaker on the map; here, the critter itself, standing in the middle
        const QImage big = _critter.scaled(_critter.size() * 2, Qt::KeepAspectRatio, Qt::FastTransformation);
        painter.drawImage(HEAD_RECT.center().x() - big.width() / 2, HEAD_RECT.bottom() - big.height() - 20, big);
    } else if (_fallbackPreview) {
        painter.setPen(QColor(91, 107, 86));
        painter.setFont(QFont(QStringLiteral("Courier New"), 12, QFont::Bold));
        painter.drawText(HEAD_RECT, Qt::AlignCenter, QStringLiteral("TALKING HEAD / BACKGROUND"));
    }
    painter.end();
    const int lineHeight = _font.maxHeight + _font.lineSpacing;
    if (lineHeight > 0) {
        int y = REPLY_Y + REPLY_TOP;
        for (const QString& line : wrap(_reply, REPLY_RIGHT - REPLY_LEFT)) {
            if (y + lineHeight > REPLY_Y + REPLY_BOTTOM) {
                break;
            }
            drawText(image, REPLY_X + REPLY_LEFT, y, line, _colors.value("text", Qt::green));
            y += lineHeight;
        }
    }
    for (int i = 0; i < _optionRects.size(); ++i) {
        const QString mood = _options[i].mood;
        const bool hover = i == _hover;
        const QString key = mood == "good" ? (hover ? "good_hover" : "good")
            : mood == "bad"                ? (hover ? "bad_hover" : "bad")
                                           : (hover ? "hover" : "text");
        int y = _optionRects[i].top();
        for (const QString& line : _optionLines[i]) {
            drawText(image, _optionRects[i].left(), y, line, _colors.value(key, Qt::green));
            y += lineHeight;
        }
    }
    return image;
}

QRect DialogueScreenWidget::target() const {
    const QSize size = QSize(SCREEN_W, SCREEN_H).scaled(this->size(), Qt::KeepAspectRatio);
    return QRect(QPoint((width() - size.width()) / 2, (height() - size.height()) / 2), size);
}

QPoint DialogueScreenWidget::toScreen(const QPoint& at) const {
    const QRect t = target();
    if (t.width() <= 0 || t.height() <= 0) {
        return { -1, -1 };
    }
    return { (at.x() - t.left()) * SCREEN_W / t.width(), (at.y() - t.top()) * SCREEN_H / t.height() };
}

int DialogueScreenWidget::optionAt(const QPoint& at) const {
    const QPoint p = toScreen(at);
    for (int i = 0; i < _optionRects.size(); ++i) {
        if (_optionRects[i].adjusted(-OPTION_LEFT, 0, 0, 1).contains(p)) {
            return i;
        }
    }
    return -1;
}

bool DialogueScreenWidget::onReply(const QPoint& at) const {
    const QPoint p = toScreen(at);
    return QRect(REPLY_X, REPLY_Y, 379, 58).contains(p);
}

void DialogueScreenWidget::paintEvent(QPaintEvent* /*event*/) {
    QPainter painter(this);
    painter.fillRect(rect(), Qt::black);
    painter.drawImage(target(), render());
}

void DialogueScreenWidget::mouseMoveEvent(QMouseEvent* event) {
    const int now = optionAt(event->position().toPoint());
    if (now != _hover) {
        _hover = now;
        setCursor(now >= 0 ? Qt::PointingHandCursor : (onReply(event->position().toPoint()) ? Qt::IBeamCursor : Qt::ArrowCursor));
        update();
    }
}

void DialogueScreenWidget::mousePressEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton) {
        const int option = optionAt(event->position().toPoint());
        if (option >= 0) {
            Q_EMIT optionClicked(option);
        }
    }
}

void DialogueScreenWidget::mouseDoubleClickEvent(QMouseEvent* event) {
    if (optionAt(event->position().toPoint()) < 0 && onReply(event->position().toPoint())) {
        Q_EMIT replyDoubleClicked();
    }
}

void DialogueScreenWidget::contextMenuEvent(QContextMenuEvent* event) {
    const int option = optionAt(event->pos());
    if (option >= 0) {
        Q_EMIT optionMenuRequested(option, event->globalPos());
    } else if (onReply(event->pos())) {
        Q_EMIT replyMenuRequested(event->globalPos());
    }
}

void DialogueScreenWidget::leaveEvent(QEvent* /*event*/) {
    _hover = -1;
    update();
}

} // namespace geck
