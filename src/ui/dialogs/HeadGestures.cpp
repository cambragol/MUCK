#include "HeadGestures.h"

#include "ui/theme/ThemeManager.h"

#include <QComboBox>
#include <QDialogButtonBox>
#include <QGridLayout>
#include <QJsonArray>
#include <QLabel>
#include <QPainter>
#include <QScrollArea>
#include <QVBoxLayout>

namespace geck {

using namespace ui::constants;

namespace {

    constexpr int HEAD_W = 388; ///< the dialogue window's head area
    constexpr int HEAD_H = 200;
    constexpr int GESTURES = 28; ///< fourteen and their halves (head_anims.ACT_POSES)
    constexpr int MOUTHS = 8;    ///< besides the one at rest
    constexpr int LIDS = 2;
    constexpr int SENTENCE_W = 460;

    /// Those a sentence can be given, in the order they are offered; the rest are the other side of one of these.
    const QList<QPair<QString, QString>>& gestureNames() {
        static const QList<QPair<QString, QString>> names{ { "plain", "None" }, { "nod", "Nod" }, { "nod_half", "Slight nod" },
            { "shake", "Shake of the head" }, { "glance", "Glance aside" }, { "glance_half", "Eyes aside" }, { "brows_up", "Brows up" },
            { "smile", "Smile" }, { "grin", "Grin" }, { "wry", "Wry" }, { "grimace", "Grimace" }, { "tired", "Tired" } };
        return names;
    }

} // namespace

HeadGestures HeadGestures::read(const QJsonObject& mood) {
    HeadGestures out;
    const QImage sheet(mood.value("png").toString());
    const QJsonArray pieces = mood.value("pieces").toArray();
    if (sheet.isNull() || pieces.size() != GESTURES * (1 + MOUTHS + LIDS)) {
        return out;
    }
    out._sheet = sheet;
    out._size = QSize(mood.value("size").toArray().at(0).toInt(), mood.value("size").toArray().at(1).toInt());
    for (const auto& piece : pieces) {
        const QJsonArray p = piece.toArray();
        out._pieces.append({ QRect(p.at(0).toInt(), p.at(1).toInt(), p.at(2).toInt(), p.at(3).toInt()), QPoint(p.at(4).toInt(), p.at(5).toInt()) });
    }
    return out;
}

HeadGestures::Steps HeadGestures::readSteps(const QJsonValue& json) {
    Steps out;
    for (const auto& step : json.toArray()) {
        out.append({ step.toArray().at(0).toInt(), step.toArray().at(1).toInt() });
    }
    return out;
}

int HeadGestures::at(const Steps& steps, int ms) {
    int now = 0;
    for (const auto& [from, what] : steps) {
        if (from > ms) {
            break;
        }
        now = what;
    }
    return now;
}

QImage HeadGestures::frame(int gesture, int mouth, int lid) const {
    QImage out(HEAD_W, HEAD_H, QImage::Format_ARGB32_Premultiplied);
    out.fill(Qt::transparent);
    if (isEmpty() || gesture < 0 || gesture >= GESTURES) {
        return out;
    }
    QPainter p(&out);
    p.setCompositionMode(QPainter::CompositionMode_Source); // a piece takes the place of what is under it
    const QPoint corner((HEAD_W - _size.width()) / 2, HEAD_H - _size.height());
    const auto put = [&](int n) { p.drawImage(corner + _pieces.at(n).to, _sheet, _pieces.at(n).from); };
    put(gesture);
    if (mouth >= 1 && mouth <= MOUTHS) {
        put(GESTURES + gesture * MOUTHS + mouth - 1);
    }
    if (lid >= 1 && lid <= LIDS) {
        put(GESTURES * (1 + MOUTHS) + gesture * LIDS + lid - 1);
    }
    return out;
}

LineGesturesDialog::LineGesturesDialog(const QString& line, const QList<QPair<QString, QString>>& cues, QWidget* parent)
    : QDialog(parent) {
    setWindowTitle(QString("Gestures: %1").arg(line));
    setModal(true);
    auto* main = new QVBoxLayout(this);
    main->setSpacing(ui::theme::spacing::LOOSE);
    auto* hint = new QLabel("What it does at each sentence. They were picked by what is said; its blinks come by themselves.");
    hint->setWordWrap(true);
    main->addWidget(hint);
    auto* inside = new QWidget();
    auto* grid = new QGridLayout(inside);
    for (int row = 0; row < cues.size(); ++row) {
        auto* says = new QLabel(cues.at(row).first);
        says->setWordWrap(true);
        says->setMinimumWidth(SENTENCE_W);
        auto* choice = new QComboBox();
        choice->setObjectName(QString("gesture%1").arg(row));
        for (const auto& [gesture, name] : gestureNames()) {
            choice->addItem(name, gesture);
        }
        choice->setCurrentIndex(qMax(0, choice->findData(cues.at(row).second)));
        grid->addWidget(says, row, 0);
        grid->addWidget(choice, row, 1, Qt::AlignTop);
        _sentences << cues.at(row).first;
        _choices << choice;
    }
    grid->setRowStretch(static_cast<int>(cues.size()), 1);
    auto* scroll = new QScrollArea();
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setWidget(inside);
    main->addWidget(scroll, 1);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    main->addWidget(buttons);
    resize(SENTENCE_W + 220, 320);
}

QList<QPair<QString, QString>> LineGesturesDialog::cues() const {
    QList<QPair<QString, QString>> out;
    for (int row = 0; row < _sentences.size(); ++row) {
        out.append({ _sentences.at(row), _choices.at(row)->currentData().toString() });
    }
    return out;
}

QString LineGesturesDialog::nameOf(const QString& gesture) {
    for (const auto& [own, name] : gestureNames()) {
        if (own == gesture) {
            return name;
        }
    }
    return gesture;
}

} // namespace geck
