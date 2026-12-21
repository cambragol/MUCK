#include "HeadFramingDialog.h"

#include "ui/assets/ModToolsRunner.h"
#include "ui/dialogs/HeadFramingWidget.h"
#include "ui/dialogs/HeadLookWidget.h"
#include "ui/dialogs/HeadMoveWidget.h"
#include "ui/dialogs/HeadTeethWidget.h"
#include "ui/theme/ThemeManager.h"

#include <QCheckBox>
#include <QDialogButtonBox>
#include <QJsonObject>
#include <QLabel>
#include <QPointer>
#include <QPushButton>
#include <QTabWidget>
#include <QVBoxLayout>

namespace geck {

using namespace ui::constants;

HeadFramingDialog::HeadFramingDialog(ModToolsRunner* runner, const QString& head, const QImage& screen,
    const QImage& backdrop, QWidget* parent)
    : QDialog(parent)
    , _runner(runner)
    , _head(head) {
    setWindowTitle(QString("Adjust Head: %1").arg(head));
    setModal(true);
    auto* main = new QVBoxLayout(this);
    main->setContentsMargins(ui::theme::spacing::LOOSE, ui::theme::spacing::LOOSE, ui::theme::spacing::LOOSE, ui::theme::spacing::LOOSE);
    main->setSpacing(ui::theme::spacing::LOOSE);
    _framing = new HeadFramingWidget();
    _framing->setScreen(screen);
    _framing->setBackdrop(backdrop);
    _framing->setBackdrops({ { 0, "the conversation's" } }, 0);
    _teeth = new HeadTeethWidget();
    _look = new HeadLookWidget();
    _move = new HeadMoveWidget();
    _tabs = new QTabWidget();
    _tabs->setObjectName("adjustTabs");
    for (const auto& [page, title] : std::initializer_list<std::pair<QWidget*, const char*>>{ { _framing, "Size and Place" }, { _move, "Movement" }, { _teeth, "Teeth" }, { _look, "Look" } }) {
        auto* tab = new QWidget();
        auto* layout = new QVBoxLayout(tab);
        layout->addWidget(page);
        layout->addStretch();
        _tabs->addTab(tab, title);
    }
    main->addWidget(_tabs);
    _gesturesCheck = new QCheckBox("Gestures while it speaks (three minutes more)");
    _gesturesCheck->setObjectName("adjustGesturesCheck");
    _gesturesCheck->setToolTip("It nods, glances, smiles and blinks while a line plays, in M.U.C.K.; the game itself moves only the "
                               "mouth, until an engine reads these files.");
    main->addWidget(_gesturesCheck);
    connect(_gesturesCheck, &QCheckBox::toggled, this, &HeadFramingDialog::updateButtons);
    _infoLabel = new QLabel();
    _infoLabel->setObjectName("framingInfo");
    _infoLabel->setWordWrap(true);
    main->addWidget(_infoLabel);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close);
    _closeButton = buttons->button(QDialogButtonBox::Close);
    _renderButton = buttons->addButton("Render It So", QDialogButtonBox::ActionRole);
    _renderButton->setObjectName("renderHeadButton");
    _renderButton->setToolTip("Render the head's 16 files again as it is set here (about two and a half minutes) and put them in "
                              "place of the mod's. The old ones are kept.");
    main->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::rejected, this, &HeadFramingDialog::reject);
    connect(_renderButton, &QPushButton::clicked, this, &HeadFramingDialog::render);
    connect(_framing, &HeadFramingWidget::framingChanged, this, &HeadFramingDialog::updateButtons);
    connect(_teeth, &HeadTeethWidget::teethChanged, this, &HeadFramingDialog::updateButtons);
    connect(_teeth, &HeadTeethWidget::previewWanted, this, &HeadFramingDialog::askMouth);
    connect(_look, &HeadLookWidget::lookChanged, this, &HeadFramingDialog::updateButtons);
    connect(_look, &HeadLookWidget::previewWanted, this, &HeadFramingDialog::askLook);
    connect(_framing, &HeadFramingWidget::framingChanged, _look, &HeadLookWidget::setStale); // it is shown in the window too
    connect(_move, &HeadMoveWidget::previewWanted, this, &HeadFramingDialog::askMoves);
    connect(_move, &HeadMoveWidget::moveChanged, this, [this]() {
        _teeth->setStale(); // the same face, rigged otherwise
        _look->setStale();
        updateButtons();
    });
    connect(_tabs, &QTabWidget::currentChanged, this, [this](int tab) {
        if (_busy) {
            return;
        }
        if (tab == _tabs->indexOf(_move->parentWidget())) {
            _move->refresh();
        } else if (tab == _tabs->indexOf(_teeth->parentWidget())) {
            _teeth->refresh();
        } else if (tab == _tabs->indexOf(_look->parentWidget())) {
            _look->refresh();
        }
    });
    setInfo("Finding the model the head was made from...");
    updateButtons();
    // closed before the answer: the runner is the editor's, and outlives this window
    _runner->run({ "head-open", "--name", _head }, [self = QPointer<HeadFramingDialog>(this)](const ModToolResult& result) {
        if (self) {
            self->showOpened(result);
        }
    });
}

void HeadFramingDialog::setInfo(const QString& text, bool error) {
    _infoLabel->setStyleSheet(error ? ui::theme::styles::statusError() : ui::theme::styles::statusInfo());
    _infoLabel->setText(text);
}

QString HeadFramingDialog::asSet() const {
    return _framing->framing().text() + " " + (_hasTeeth ? _teeth->teeth().text() : QString("none")) + " " + _look->look().text()
        + " " + _move->move().text() + (_gesturesCheck->isChecked() ? " gestures" : "");
}

void HeadFramingDialog::askMouth(const QString& teeth) {
    _runner->run(QStringList{ "head-mouth", _work, "--teeth=" + teeth } + _move->move().arguments(), [self = QPointer<HeadFramingDialog>(this)](const ModToolResult& result) {
        if (!self) {
            return;
        }
        if (result.ok) {
            self->_teeth->showMouth(result.json);
        } else {
            self->_teeth->showProblem(result.error);
        }
    });
}

void HeadFramingDialog::askLook(const QStringList& look) {
    _runner->run(QStringList{ "head-look", _work, "--framing=" + _framing->framing().text() } + look + _move->move().arguments(),
        [self = QPointer<HeadFramingDialog>(this)](const ModToolResult& result) {
            if (!self) {
                return;
            }
            if (result.ok) {
                self->_look->showLook(result.json);
            } else {
                self->_look->showProblem(result.error);
            }
        });
}

void HeadFramingDialog::askMoves(const QStringList& move) {
    _runner->run(QStringList{ "head-move", _work } + move, [self = QPointer<HeadFramingDialog>(this)](const ModToolResult& result) {
        if (!self) {
            return;
        }
        if (result.ok) {
            self->_move->showMoves(result.json);
        } else {
            self->_move->showProblem(result.error);
        }
    });
}

void HeadFramingDialog::updateButtons() {
    _framing->setEnabled(!_busy);
    _teeth->setEnabled(!_busy);
    _look->setEnabled(!_busy);
    _move->setEnabled(!_busy);
    _gesturesCheck->setEnabled(!_busy);
    _closeButton->setEnabled(!_busy || !_framing->hasStill());
    _renderButton->setEnabled(!_busy && _framing->hasStill() && asSet() != _madeAs);
}

void HeadFramingDialog::showOpened(const ModToolResult& result) {
    _busy = false;
    if (!result.ok) {
        setInfo(result.error, true);
        updateButtons();
        return;
    }
    const QJsonObject still = result.json.value("still").toObject();
    _framing->setStill(QImage(still.value("png").toString()), still);
    HeadFraming now;
    if (!HeadFraming::read(result.json.value("framing").toObject(), now)) {
        now = HeadFraming(); // rendered before a size could be chosen: at Fallout 2's own heads'
    }
    _framing->setFraming(now);
    _work = result.json.value("work").toString();
    const QJsonValue teeth = result.json.value("teeth");
    HeadTeeth stand;
    const bool known = HeadTeeth::read(teeth, stand);
    _hasTeeth = teeth.toBool(true) || known;
    _teeth->setTeeth(stand);
    _teeth->setOn(_hasTeeth);
    _teeth->setReady(true);
    _look->setLook(HeadLook::read(result.json.value("look")));
    _look->setReady(true);
    const QJsonValue moves = result.json.value("move");
    _move->setMove(HeadMove::read(moves));
    _move->setReady(true);
    _gesturesCheck->setChecked(result.json.value("gestures").toBool());
    // a head made before its teeth could be set has them showing through its lips, and one made before its moves could be turns
    // with its shoulders: it can be rendered as it is
    _madeAs = (known || !_hasTeeth) && moves.isObject() ? asSet() : QString();
    setInfo("Drag the head to move it, turn the wheel to size it. Where the model was cut off and it shows, it is red; "
            "Fit hides it. Its glasses, its eyes and its mouth are set in the Movement tab, its teeth in the Teeth tab, its clay and its "
            "eyes' colour in the Look tab. Render It So makes the head's files again as it is set here.");
    updateButtons();
}

void HeadFramingDialog::render() {
    if (_busy || !_framing->hasStill()) {
        return;
    }
    _busy = true;
    const QString as = asSet();
    setInfo(QString("Rendering every frame of the head as it is set here, about %1 minutes...").arg(_gesturesCheck->isChecked() ? "six" : "three"));
    updateButtons();
    const QStringList how{ "head-resize", "--name", _head, "--framing=" + _framing->framing().text(),
        "--teeth=" + (_hasTeeth ? _teeth->teeth().text() : QString("none")) };
    const QString gestures = QString("--gestures=%1").arg(_gesturesCheck->isChecked() ? "yes" : "no");
    _runner->run(how + _look->look().arguments() + _move->move().arguments() + QStringList{ gestures }, [this, as](const ModToolResult& result) {
        _busy = false;
        if (!result.ok) {
            setInfo("Not rendered: the head is as it was.\n" + result.error, true);
            updateButtons();
            return;
        }
        _madeAs = as;
        _rendered = true;
        const QJsonObject still = result.json.value("still").toObject();
        if (const QImage picture(still.value("png").toString()); !picture.isNull()) {
            _framing->setStill(picture, still);
        }
        _infoLabel->setStyleSheet(ui::theme::styles::statusSuccess());
        _infoLabel->setText(QString("%1 is rendered so in your mod. Tools > Apply New Art puts it in the game.").arg(_head));
        updateButtons();
        emit headRendered();
    });
}

void HeadFramingDialog::reject() {
    if (_busy && _framing->hasStill()) {
        return; // the render is writing the head's files
    }
    QDialog::reject();
}

} // namespace geck
