#include "MakeTalkingHeadDialog.h"

#include "ui/QtDialogs.h"
#include "ui/assets/ModToolsRunner.h"
#include "ui/dialogs/HeadFramingWidget.h"
#include "ui/dialogs/HeadLookWidget.h"
#include "ui/dialogs/HeadMoveWidget.h"
#include "ui/dialogs/HeadTeethWidget.h"
#include "ui/dialogs/JointMarksWidget.h"
#include "ui/dialogs/SoundPlayback.h"
#include "ui/theme/ThemeManager.h"

#include <QBuffer>
#include <QCheckBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QMovie>
#include <QPixmap>
#include <QProcess>
#include <QPushButton>
#include <QRegularExpression>
#include <QRegularExpressionValidator>
#include <QSaveFile>
#include <QTabWidget>
#include <QTableWidget>
#include <QTimer>
#include <QVBoxLayout>
#include <QInputDialog>

#include <algorithm>

namespace geck {

using namespace ui::constants;

namespace {

    constexpr int MARKS_W = 560;
    constexpr int MARKS_H = 430;
    constexpr int HEAD_W = 582; ///< the dialogue window's head area (388 x 200), half as big again
    constexpr int HEAD_H = 300;
    constexpr int NAME_DELAY_MS = 350;
    constexpr int TICK_MS = 25;

    QPixmap headPixmap(const QImage& image) {
        return QPixmap::fromImage(image.scaled(HEAD_W, HEAD_H, Qt::KeepAspectRatio, Qt::FastTransformation));
    }

} // namespace

MakeTalkingHeadDialog::MakeTalkingHeadDialog(ModToolsRunner* runner, QWidget* parent)
    : QDialog(parent)
    , _runner(runner) {
    setWindowTitle("Make Talking Head from 3D Model");
    setModal(true);
    setupUI();
    _nameTimer = new QTimer(this);
    _nameTimer->setSingleShot(true);
    _nameTimer->setInterval(NAME_DELAY_MS);
    connect(_nameTimer, &QTimer::timeout, this, &MakeTalkingHeadDialog::checkName);
    _playTimer = new QTimer(this);
    _playTimer->setInterval(TICK_MS);
    connect(_playTimer, &QTimer::timeout, this, &MakeTalkingHeadDialog::tickPlaying);
    updateButtons();
}

MakeTalkingHeadDialog::~MakeTalkingHeadDialog() {
    sound::stop();
}

void MakeTalkingHeadDialog::setupUI() {
    auto* main = new QVBoxLayout(this);
    main->setContentsMargins(ui::theme::spacing::LOOSE, ui::theme::spacing::LOOSE, ui::theme::spacing::LOOSE, ui::theme::spacing::LOOSE);
    main->setSpacing(ui::theme::spacing::LOOSE);

    auto* modelRow = new QHBoxLayout();
    modelRow->addWidget(new QLabel("Model:"));
    _modelEdit = new QLineEdit();
    _modelEdit->setReadOnly(true);
    _modelEdit->setPlaceholderText("A head or a bust, facing you: .glb, .gltf, .fbx, .obj, .dae or .blend");
    modelRow->addWidget(_modelEdit, 1);
    _chooseButton = new QPushButton("Choose...");
    connect(_chooseButton, &QPushButton::clicked, this, &MakeTalkingHeadDialog::chooseModel);
    modelRow->addWidget(_chooseButton);
    _turnButton = new QPushButton("Turn It");
    _turnButton->setObjectName("turnButton");
    _turnButton->setToolTip("Read it again turned a quarter round, for a model that does not face you in the views");
    connect(_turnButton, &QPushButton::clicked, this, [this]() { loadModelTurned(_modelPath, (_turn + 90) % 360); });
    modelRow->addWidget(_turnButton);
    main->addLayout(modelRow);

    auto* panes = new QHBoxLayout();
    panes->setSpacing(ui::theme::spacing::LOOSE);
    auto* modelBox = new QGroupBox("The head");
    auto* modelLayout = new QVBoxLayout(modelBox);
    _tabs = new QTabWidget();
    _tabs->setObjectName("headTabs");

    auto* faceTab = new QWidget();
    auto* faceLayout = new QVBoxLayout(faceTab);
    _points = new JointMarksWidget();
    _points->setObjectName("facePoints");
    _points->setFixedSize(MARKS_W, MARKS_H);
    faceLayout->addWidget(_points);
    auto* pointRow = new QHBoxLayout();
    _mirrorCheck = new QCheckBox("Left and right together");
    _mirrorCheck->setObjectName("mirrorCheck");
    _mirrorCheck->setChecked(true);
    _mirrorCheck->setToolTip("Moving a point on one side moves its twin on the other as its mirror image");
    pointRow->addWidget(_mirrorCheck);
    _resetButton = new QPushButton("Back to the Guess");
    _resetButton->setObjectName("resetPointsButton");
    pointRow->addWidget(_resetButton);
    _pointLabel = new QLabel();
    pointRow->addWidget(_pointLabel, 1);
    faceLayout->addLayout(pointRow);
    auto* hint = new QLabel("The head from the front and from its right side. Each dot is a point the face is rigged "
                            "from: its pupils, the corners and tops of its eyes, brows, cheeks, the bottom of its "
                            "nose, its lips and mouth corners, chin and crown (red: its left, blue: its right). "
                            "<b>Drag a dot</b> to where that point is, then press Test. The jaw's hinge, the "
                            "neck's pivot, and the throat and the nape where its clothes begin are set in the side "
                            "view. If it wears <b>glasses</b> or a patch, say so in the Movement tab. <b>Turn the mouse wheel</b> over a view to zoom "
                            "in; drag an empty spot to move about, double-click one to see it whole.");
    hint->setWordWrap(true);
    hint->setMaximumWidth(MARKS_W);
    faceLayout->addWidget(hint);
    faceLayout->addStretch();
    connect(_points, &JointMarksWidget::jointsEdited, this, &MakeTalkingHeadDialog::pointsMoved);
    connect(_points, &JointMarksWidget::hovered, _pointLabel, &QLabel::setText);
    connect(_mirrorCheck, &QCheckBox::toggled, _points, &JointMarksWidget::setMirror);
    connect(_resetButton, &QPushButton::clicked, this, [this]() {
        _points->setJoints(_guess);
        pointsMoved();
    });
    _tabs->addTab(faceTab, "Face");

    _moveTab = new QWidget();
    auto* moveLayout = new QVBoxLayout(_moveTab);
    _move = new HeadMoveWidget();
    _move->setObjectName("headMove");
    moveLayout->addWidget(_move);
    moveLayout->addStretch();
    connect(_move, &HeadMoveWidget::previewWanted, this, &MakeTalkingHeadDialog::askMoves);
    connect(_move, &HeadMoveWidget::moveChanged, this, [this]() {
        _teeth->setStale(); // the same face, rigged otherwise
        _look->setStale();
        settingsChanged();
        setInfo("How it moves was changed: the pictures show it in some twenty seconds. Press Test to render the head so.");
    });
    _tabs->addTab(_moveTab, "Movement");

    auto* sizeTab = new QWidget();
    auto* sizeLayout = new QVBoxLayout(sizeTab);
    _framing = new HeadFramingWidget();
    _framing->setObjectName("headFraming");
    sizeLayout->addWidget(_framing);
    auto* sizeHint = new QLabel("The head in the game's dialogue window, as the Test will render it. <b>Drag it</b> to move it "
                                "(the arrow keys move it a pixel), <b>turn the mouse wheel</b> to size it. Where the model was "
                                "cut off and that edge shows, it is red: Fit finds the size that hides it. The game draws a "
                                "head as its files have it, so after a change press Test.");
    sizeHint->setWordWrap(true);
    sizeHint->setMaximumWidth(MARKS_W);
    sizeLayout->addWidget(sizeHint);
    sizeLayout->addStretch();
    connect(_framing, &HeadFramingWidget::framingChanged, this, &MakeTalkingHeadDialog::framingMoved);
    connect(_framing, &HeadFramingWidget::backdropChosen, this, &MakeTalkingHeadDialog::askScreen);
    _tabs->addTab(sizeTab, "Size and Place");

    _teethTab = new QWidget();
    auto* teethLayout = new QVBoxLayout(_teethTab);
    _teeth = new HeadTeethWidget();
    _teeth->setObjectName("headTeeth");
    teethLayout->addWidget(_teeth);
    teethLayout->addStretch();
    connect(_teeth, &HeadTeethWidget::previewWanted, this, &MakeTalkingHeadDialog::askMouth);
    connect(_teeth, &HeadTeethWidget::teethChanged, this, [this]() {
        settingsChanged();
        setInfo("The teeth were moved: the pictures show them in a few seconds. Press Test to render the head so.");
    });
    _tabs->addTab(_teethTab, "Teeth");

    _lookTab = new QWidget();
    auto* lookLayout = new QVBoxLayout(_lookTab);
    _look = new HeadLookWidget();
    _look->setObjectName("headLook");
    lookLayout->addWidget(_look);
    lookLayout->addStretch();
    connect(_look, &HeadLookWidget::previewWanted, this, &MakeTalkingHeadDialog::askLook);
    connect(_look, &HeadLookWidget::lookChanged, this, [this]() {
        settingsChanged();
        setInfo("Its look was changed: the pictures show it in some ten seconds. Press Test to render the head so.");
    });
    _tabs->addTab(_lookTab, "Look");
    connect(_tabs, &QTabWidget::currentChanged, this, [this]() {
        if (_tabs->currentWidget() == _teethTab) {
            _teeth->refresh();
        } else if (_tabs->currentWidget() == _lookTab) {
            _look->refresh();
        } else if (_tabs->currentWidget() == _moveTab) {
            _move->refresh();
        }
    });

    auto* voiceTab = new QWidget();
    _voiceTab = voiceTab;
    auto* voiceLayout = new QVBoxLayout(voiceTab);
    _lineTable = new QTableWidget(0, 5);
    _lineTable->setObjectName("lineTable");
    _lineTable->setHorizontalHeaderLabels({ "Line", "Recording", "Words", "Gestures", "Sound" });
    _lineTable->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
    _lineTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    _lineTable->setSelectionMode(QAbstractItemView::SingleSelection);
    _lineTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    _lineTable->setMinimumHeight(MARKS_H - 40);
    voiceLayout->addWidget(_lineTable, 1);
    auto* lineRow = new QHBoxLayout();
    _addLineButton = new QPushButton("Add Line...");
    _addLineButton->setObjectName("addLineButton");
    _addLineButton->setToolTip("A recording of one line (.wav; .mp3, .ogg and the rest where ffmpeg is installed), "
                               "and the words it says");
    connect(_addLineButton, &QPushButton::clicked, this, &MakeTalkingHeadDialog::chooseLine);
    _removeLineButton = new QPushButton("Remove");
    _removeLineButton->setObjectName("removeLineButton");
    connect(_removeLineButton, &QPushButton::clicked, this, &MakeTalkingHeadDialog::removeLine);
    _playButton = new QPushButton("Play");
    _playButton->setObjectName("playButton");
    _playButton->setToolTip("The line on the head's mouths, as the game plays it, with its sound");
    connect(_playButton, &QPushButton::clicked, this, &MakeTalkingHeadDialog::playLine);
    lineRow->addWidget(_addLineButton);
    lineRow->addWidget(_removeLineButton);
    _gesturesButton = new QPushButton("Gestures...");
    _gesturesButton->setObjectName("gesturesButton");
    _gesturesButton->setToolTip("What the head does at each sentence of the line: a nod, a glance, a smile. Needs a Test with "
                                "\"Gestures while it speaks\" on to be seen");
    connect(_gesturesButton, &QPushButton::clicked, this, &MakeTalkingHeadDialog::editGestures);
    lineRow->addWidget(_playButton);
    lineRow->addWidget(_gesturesButton);
    lineRow->addStretch();
    voiceLayout->addLayout(lineRow);
    auto* voiceHint = new QLabel("Each line is made the game's speech (22050 Hz, one level) and given its lip-sync, "
                                 "read from the sound and its words by Rhubarb Lip Sync. In a dialogue's .msg, a "
                                 "line plays its sound when it names it in its middle field: "
                                 "<code>{100}{name}{What it says.}</code>");
    voiceHint->setWordWrap(true);
    voiceHint->setMaximumWidth(MARKS_W);
    voiceLayout->addWidget(voiceHint);
    connect(_lineTable, &QTableWidget::itemSelectionChanged, this, &MakeTalkingHeadDialog::updateButtons);
    connect(_lineTable, &QTableWidget::cellDoubleClicked, this, [this]() { playLine(); });
    _tabs->addTab(voiceTab, "Voice");
    modelLayout->addWidget(_tabs);
    panes->addWidget(modelBox);

    auto* testBox = new QGroupBox("Test: the head as the dialogue window shows it");
    auto* testLayout = new QVBoxLayout(testBox);
    _headLabel = new QLabel("Test shows the head here: its blinks, glances, nods and changes of mood, as the game "
                            "plays them. Play shows a line on its mouths.");
    _headLabel->setObjectName("headLabel");
    _headLabel->setAlignment(Qt::AlignCenter);
    _headLabel->setWordWrap(true);
    _headLabel->setMinimumSize(HEAD_W, HEAD_H);
    _headLabel->setStyleSheet("QLabel { background: #141210; color: #ddd; }");
    testLayout->addWidget(_headLabel);
    testLayout->addStretch();
    panes->addWidget(testBox, 1);
    main->addLayout(panes, 1);

    auto* form = new QFormLayout();
    auto* nameRow = new QHBoxLayout();
    _nameEdit = new QLineEdit();
    _nameEdit->setObjectName("headNameEdit");
    _nameEdit->setMaxLength(5);
    _nameEdit->setValidator(new QRegularExpressionValidator(QRegularExpression("[a-z][a-z0-9]{0,4}"), _nameEdit));
    _nameEdit->setPlaceholderText("5 letters");
    _nameEdit->setMaximumWidth(90);
    _nameEdit->setToolTip("The head's name: five letters or numbers, as the game's are (mrcus, elder). Its files are "
                          "this and two or three letters (mrcusnp.frm), and its lines are in sound\\speech\\<name>.");
    nameRow->addWidget(_nameEdit);
    _teethCheck = new QCheckBox("Teeth behind the lips");
    _teethCheck->setObjectName("teethCheck");
    _teethCheck->setChecked(true);
    _teethCheck->setToolTip("A row of teeth is made behind the lips, which show on the open sounds. Leave it off for "
                            "a model whose mouth has teeth of its own.");
    nameRow->addWidget(_teethCheck);
    _gesturesCheck = new QCheckBox("Gestures while it speaks");
    _gesturesCheck->setObjectName("gesturesCheck");
    _gesturesCheck->setToolTip("It nods, glances, smiles and blinks while a line plays. The Test takes about three minutes more, "
                               "and the head has three more files. Play in the Voice tab and the dialogue editor show it; the "
                               "game itself moves only the mouth, until an engine reads these files. They do no harm there.");
    nameRow->addWidget(_gesturesCheck);
    _testButton = new QPushButton("Test");
    _testButton->setObjectName("testButton");
    _testButton->setToolTip("Rig the face from its points and render every frame the game needs (about three "
                            "minutes): see it before Make Talking Head puts it in the mod");
    connect(_testButton, &QPushButton::clicked, this, &MakeTalkingHeadDialog::runTest);
    nameRow->addWidget(_testButton);
    nameRow->addStretch();
    form->addRow("Head name:", nameRow);
    _problemLabel = new QLabel();
    _problemLabel->setStyleSheet(ui::theme::styles::statusError());
    _problemLabel->setWordWrap(true);
    form->addRow(QString(), _problemLabel);
    main->addLayout(form);

    _infoLabel = new QLabel();
    _infoLabel->setObjectName("infoLabel");
    _infoLabel->setWordWrap(true);
    main->addWidget(_infoLabel);
    auto* note = new QLabel("Make Talking Head puts the head's 16 files and its lines into your mod. Tools > Apply "
                            "New Art puts them in the game; a script shows the head with start_gdialog(), by the "
                            "number it is given.");
    note->setWordWrap(true);
    main->addWidget(note);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close);
    _makeButton = buttons->addButton("Make Talking Head", QDialogButtonBox::ActionRole);
    _makeButton->setObjectName("makeButton");
    connect(_makeButton, &QPushButton::clicked, this, &MakeTalkingHeadDialog::make);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    main->addWidget(buttons);

    connect(_nameEdit, &QLineEdit::textEdited, this, [this]() {
        _nameEdited = !_nameEdit->text().isEmpty();
        scheduleNameCheck();
    });
    connect(_teethCheck, &QCheckBox::toggled, this, [this](bool on) {
        _teeth->setOn(on);
        settingsChanged();
        if (_tabs->currentWidget() == _teethTab) {
            _teeth->refresh();
        }
    });
    connect(_gesturesCheck, &QCheckBox::toggled, this, [this](bool on) {
        settingsChanged();
        setInfo(on ? "Press Test to make its gestures: about three minutes more. Then Play in the Voice tab shows a line with them."
                   : "Press Test to render the head without gestures.");
    });
    resize(1240, 820);
}

// ---------------------------------------------------------------- state

void MakeTalkingHeadDialog::setBusy(const QString& text) {
    _busy = true;
    setInfo(text);
    updateButtons();
}

void MakeTalkingHeadDialog::setInfo(const QString& text, bool error) {
    _infoLabel->setStyleSheet(error ? ui::theme::styles::statusError() : ui::theme::styles::statusInfo());
    _infoLabel->setText(text);
}

void MakeTalkingHeadDialog::settingsChanged() {
    ++_settingsSerial;
    _testOk = false;
    updateButtons();
}

QString MakeTalkingHeadDialog::headName() const {
    return _nameEdit->text().trimmed().toLower();
}

void MakeTalkingHeadDialog::updateButtons() {
    const bool loaded = !_work.isEmpty();
    _chooseButton->setEnabled(!_busy);
    _turnButton->setEnabled(!_busy && !_modelPath.isEmpty());
    _testButton->setEnabled(!_busy && loaded);
    _points->setEnabled(loaded);
    _resetButton->setEnabled(_pointsMoved && loaded);
    _addLineButton->setEnabled(loaded);
    const int row = _lineTable->currentRow();
    _removeLineButton->setEnabled(row >= 0 && row < lineCount() && !_lines[row].busy);
    _playButton->setEnabled(row >= 0 && row < lineCount() && _lines[row].made);
    _gesturesButton->setEnabled(row >= 0 && row < lineCount() && _lines[row].made && !_lines[row].busy && !_lines[row].cues.isEmpty());
    const bool linesBusy = std::any_of(_lines.begin(), _lines.end(), [](const Line& l) { return l.busy; });
    _makeButton->setEnabled(!_busy && _testOk && _nameOk && !linesBusy);
    QString why;
    if (loaded && !_busy) {
        if (!_testOk) {
            why = "Still needed: a Test of the face as it is now";
        } else if (!_nameOk) {
            why = "Still needed: a free head name";
        } else if (linesBusy) {
            why = "Still needed: the lines' sound, being made";
        }
    }
    _makeButton->setToolTip(why);
}

// ---------------------------------------------------------------- the model and its points

void MakeTalkingHeadDialog::chooseModel() {
    const QString path = QtDialogs::openFile(this, "Choose a 3D Model of a Head",
        "3D models (*.glb *.gltf *.fbx *.obj *.dae *.blend);;All Files (*.*)");
    if (!path.isEmpty()) {
        loadModel(path);
    }
}

void MakeTalkingHeadDialog::loadModel(const QString& path) {
    loadModelTurned(path, 0);
}

void MakeTalkingHeadDialog::loadModelTurned(const QString& path, int turn) {
    if (_busy || path.isEmpty()) {
        return;
    }
    stopPlaying();
    _modelPath = path;
    _turn = turn;
    _work.clear();
    _testOk = false;
    _pointsMoved = false;
    _guess.clear();
    _points->clear();
    _framing->clear();
    _teeth->setReady(false);
    _look->setReady(false);
    _move->setReady(false);
    _foundNeck.clear();
    _gestures = HeadGestures();
    ++_modelSerial;
    _still = QJsonObject();
    _modelEdit->setText(QDir::toNativeSeparators(path));
    if (!_nameEdited) {
        _nameEdit->clear();
    }
    setBusy(turn ? QString("Reading the model turned %1 degrees...").arg(turn)
                 : QString("Reading the model and guessing its face's points..."));
    _runner->run({ "head-load", path, "--turn", QString::number(turn) },
        [this](const ModToolResult& result) { showLoaded(result); });
}

void MakeTalkingHeadDialog::showLoaded(const ModToolResult& result) {
    _busy = false;
    if (!result.ok) {
        setInfo("Not read.\n" + result.error, true);
        updateButtons();
        return;
    }
    _work = result.json.value("work").toString();
    const QJsonObject view = result.json.value("view").toObject();
    const auto point = [](const QJsonValue& v) {
        const QJsonArray a = v.toArray();
        return QVector3D(static_cast<float>(a.at(0).toDouble()), static_cast<float>(a.at(1).toDouble()),
            static_cast<float>(a.at(2).toDouble()));
    };
    JointMarksWidget::View frame;
    frame.size = view.value("size").toDouble();
    frame.scale = view.value("scale").toDouble();
    frame.centre = QVector3D(static_cast<float>(view.value("cx").toDouble()),
        static_cast<float>(view.value("cy").toDouble()), static_cast<float>(view.value("cz").toDouble()));
    frame.lo = point(view.value("lo"));
    frame.hi = point(view.value("hi"));
    _guess.clear();
    const QJsonObject joints = result.json.value("joints").toObject();
    for (auto it = joints.constBegin(); it != joints.constEnd(); ++it) {
        _guess.insert(it.key(), point(it.value()));
    }
    QList<QPair<QString, QString>> bones;
    for (const auto& bone : result.json.value("bones").toArray()) {
        bones.append({ bone.toArray().at(0).toString(), bone.toArray().at(1).toString() });
    }
    QHash<QString, QString> labels;
    const QJsonObject names = result.json.value("labels").toObject();
    for (auto it = names.constBegin(); it != names.constEnd(); ++it) {
        labels.insert(it.key(), it.value().toString());
    }
    _points->setBones(bones);
    _points->setLabels(labels);
    _points->setModel(QImage(result.json.value("front").toString()), QImage(result.json.value("side").toString()), frame);
    _points->setJoints(_guess);
    for (const char* dot : { "Throat", "Nape" }) {
        if (_guess.contains(dot)) {
            _foundNeck.insert(dot, _guess.value(dot));
        }
    }
    // a face is mirrored across its own middle: where the model's pupils' midpoint is
    if (_guess.contains("L Pupil") && _guess.contains("R Pupil")) {
        _points->setMirrorAxis((_guess.value("L Pupil").x() + _guess.value("R Pupil").x()) / 2.0);
    }
    _tabs->setCurrentIndex(0);
    // in the dialogue window at the smallest size that hides where the model was cut off
    _still = result.json.value("still").toObject();
    if (const QImage still(_still.value("png").toString()); !still.isNull()) {
        _loading = true;
        _framing->setStill(still, _still);
        _framing->fit();
        _loading = false;
    }
    _teeth->setTeeth(HeadTeeth());
    _teeth->setReady(true);
    _look->setLook(HeadLook());
    _look->setReady(true);
    _move->setMove(HeadMove());
    _move->setReady(true);
    if (!_screenAsked) {
        _screenAsked = true;
        askScreen(0);
    }
    setInfo("Read. The face's points are a guess from its shape: check them, then the Test comes by itself.");
    if (_nameEdit->text().isEmpty()) {
        scheduleNameCheck();
    }
    updateButtons();
    runTest();
}

void MakeTalkingHeadDialog::askScreen(int backdrop) {
    _runner->run({ "head-screen", "--bg", QString::number(backdrop) }, [this](const ModToolResult& result) {
        if (!result.ok) {
            return; // no game to read its screen from: the window alone is shown
        }
        _framing->setScreen(QImage(result.json.value("screen").toString()));
        _framing->setBackdrop(QImage(result.json.value("backdrop").toString()));
        QList<QPair<int, QString>> names;
        for (const auto& b : result.json.value("backdrops").toArray()) {
            names.append({ b.toObject().value("index").toInt(), b.toObject().value("name").toString() });
        }
        _framing->setBackdrops(names, result.json.value("bg").toInt());
    });
}

void MakeTalkingHeadDialog::askMouth(const QString& teeth) {
    if (_pointsMoved && !writePoints()) {
        _teeth->showProblem("The points could not be saved to " + pointsFile());
        return;
    }
    QStringList args = QStringList{ "head-mouth", _work, "--teeth=" + teeth } + _move->move().arguments();
    if (_pointsMoved) {
        args << "--points" << pointsFile();
    }
    _runner->run(args, [this, model = _modelSerial](const ModToolResult& result) {
        if (model != _modelSerial) {
            return; // another model was read meanwhile
        }
        if (result.ok) {
            _teeth->showMouth(result.json);
        } else {
            _teeth->showProblem(result.error);
        }
    });
}

void MakeTalkingHeadDialog::askLook(const QStringList& look) {
    if (_pointsMoved && !writePoints()) {
        _look->showProblem("The points could not be saved to " + pointsFile());
        return;
    }
    QStringList args = QStringList{ "head-look", _work } + look + _move->move().arguments();
    if (_pointsMoved) {
        args << "--points" << pointsFile();
    }
    if (_framing->hasStill()) {
        args << "--framing=" + _framing->framing().text();
    }
    _runner->run(args, [this, model = _modelSerial](const ModToolResult& result) {
        if (model != _modelSerial) {
            return; // another model was read meanwhile
        }
        if (result.ok) {
            _look->showLook(result.json);
        } else {
            _look->showProblem(result.error);
        }
    });
}

void MakeTalkingHeadDialog::askMoves(const QStringList& move) {
    if (_pointsMoved && !writePoints()) {
        _move->showProblem("The points could not be saved to " + pointsFile());
        return;
    }
    QStringList args = QStringList{ "head-move", _work } + move;
    if (_pointsMoved) {
        args << "--points" << pointsFile();
    }
    _runner->run(args, [this, model = _modelSerial](const ModToolResult& result) {
        if (model != _modelSerial) {
            return; // another model was read meanwhile
        }
        if (result.ok) {
            _move->showMoves(result.json);
            showNeck(result.json.value("neck").toObject());
        } else {
            _move->showProblem(result.error);
        }
    });
}

void MakeTalkingHeadDialog::showNeck(const QJsonObject& neck) {
    QHash<QString, QVector3D> joints = _points->joints();
    bool put = false;
    for (auto it = _foundNeck.begin(); it != _foundNeck.end(); ++it) {
        const QJsonArray at = neck.value(it.key()).toArray();
        if (at.size() == 3 && joints.value(it.key()) == it.value()) {
            it.value() = QVector3D(static_cast<float>(at.at(0).toDouble()), static_cast<float>(at.at(1).toDouble()),
                static_cast<float>(at.at(2).toDouble()));
            joints.insert(it.key(), it.value());
            put = true;
        }
    }
    if (put) {
        _points->setJoints(joints);
    }
}

void MakeTalkingHeadDialog::syncFraming() {
    const QJsonObject was = _still.value("points").toObject();
    if (!_framing->hasStill() || was.isEmpty()) {
        return;
    }
    const auto& now = _points->joints();
    const auto at = [&](const QString& name, int axis) {
        return std::pair<double, double>{ was.value(name).toArray().at(axis).toDouble(),
            axis == 0 ? now.value(name).x() : now.value(name).z() };
    };
    const auto [top0, top] = at("Top", 2);
    const auto [chin0, chin] = at("Chin", 2);
    const auto [left0, left] = at("L Pupil", 0);
    const auto [right0, right] = at("R Pupil", 0);
    if (top0 - chin0 <= 0.0) {
        return;
    }
    // window rows to a unit of the model, at the depth of its eyes
    const double rows = (_framing->stillChin() - _framing->stillTop()) / (top0 - chin0);
    _framing->setDots(_framing->stillTop() + (top0 - top) * rows, _framing->stillTop() + (top0 - chin) * rows,
        ((left0 + right0) - (left + right)) / 2.0 * rows); // its left, at lower x, is on the viewer's right
}

void MakeTalkingHeadDialog::framingMoved() {
    if (_loading) {
        return;
    }
    _look->setStale(); // it is shown in the window there too
    settingsChanged();
    setInfo(_busy ? "The head was sized or moved. The Test being made now is at the size it was: when it is done, press "
                    "Test again."
                  : "The head was sized or moved: press Test to render it so.");
}

void MakeTalkingHeadDialog::pointsMoved() {
    _pointsMoved = true;
    syncFraming();
    _teeth->setStale();
    _look->setStale();
    _move->setStale();
    settingsChanged();
    setInfo(_busy ? "A point was moved. The Test being made now is of the points as they were: when it is done, "
                    "press Test again."
                  : "A point was moved: press Test to rig the face from the points as they are now.");
}

QString MakeTalkingHeadDialog::pointsFile() const {
    return QDir::toNativeSeparators(QDir(_work).filePath("points_moved.json"));
}

bool MakeTalkingHeadDialog::writePoints() {
    QJsonObject out;
    const auto& joints = _points->joints();
    for (auto it = joints.constBegin(); it != joints.constEnd(); ++it) {
        if (_foundNeck.contains(it.key()) && _foundNeck.value(it.key()) == it.value()) {
            continue; // found by the tools, and found again for the dots as they are now
        }
        out.insert(it.key(), QJsonArray{ it.value().x(), it.value().y(), it.value().z() });
    }
    QSaveFile file(pointsFile());
    return file.open(QIODevice::WriteOnly) && file.write(QJsonDocument(out).toJson()) > 0 && file.commit();
}

// ---------------------------------------------------------------- Test

QStringList MakeTalkingHeadDialog::testArguments() const {
    // the files are named for the test: a name not yet checked is the test's own
    const QString name = QRegularExpression("^[a-z][a-z0-9]{4}$").match(headName()).hasMatch() ? headName() : "thtst";
    QStringList args{ _work, "--name", name };
    if (_pointsMoved) {
        args << "--points" << pointsFile();
    }
    if (!_teethCheck->isChecked()) {
        args << "--no-teeth";
    } else if (!_work.isEmpty()) {
        args << "--teeth=" + _teeth->teeth().text();
    }
    if (_framing->hasStill()) {
        args << "--framing=" + _framing->framing().text();
    }
    if (!_work.isEmpty()) {
        args << _look->look().arguments() << _move->move().arguments();
    }
    if (_gesturesCheck->isChecked()) {
        args << "--gestures";
    }
    return args;
}

void MakeTalkingHeadDialog::runTest() {
    if (_busy || _work.isEmpty()) {
        return;
    }
    if (_pointsMoved && !writePoints()) {
        setInfo("The points could not be saved to " + pointsFile(), true);
        return;
    }
    stopPlaying();
    _testSerial = _settingsSerial;
    _testing = true;
    setBusy(QString("Testing: the face rigged from its points and every frame rendered (about %1 minutes). The dots "
                    "can be moved meanwhile, and lines added.")
            .arg(_gesturesCheck->isChecked() ? "six" : "three"));
    _runner->run(QStringList{ "head-test" } + testArguments(), [this](const ModToolResult& result) { showTest(result); });
}

void MakeTalkingHeadDialog::showTest(const ModToolResult& result) {
    _busy = false;
    _testing = false;
    if (!result.ok) {
        _testOk = false;
        setInfo("No Test.\n" + result.error, true);
        updateButtons();
        return;
    }
    _testName = result.json.value("name").toString();
    _rest = QImage(result.json.value("rest").toString());
    _mouths.clear();
    for (const auto& m : result.json.value("mouths").toArray()) {
        _mouths.append(QImage(m.toString()));
    }
    _gestures = HeadGestures::read(result.json.value("gestures").toObject().value("n").toObject());
    showMovie(result.json.value("preview").toString());
    _testOk = _testSerial == _settingsSerial;
    if (_testOk) {
        showNeck(result.json.value("neck").toObject());
    }
    if (const QImage still(result.json.value("still").toObject().value("png").toString()); !still.isNull()) {
        _still = result.json.value("still").toObject();
        _framing->setStill(still, _still);
        if (!_testOk) {
            syncFraming(); // the dots were moved while it was made
        }
    }
    setInfo(_testOk ? QString("The Test is the head as the game will show it. Add its lines in the Voice tab, then "
                              "Make Talking Head.")
                    : QString("This Test is of the points, the moves, the size, the teeth or the look as they were when it was asked for: press "
                              "Test to see them as they are now."));
    updateButtons();
}

void MakeTalkingHeadDialog::showMovie(const QString& gif) {
    // read whole and played from memory: a file a movie plays from stays open, and the next Test clears it away
    stopMovie();
    QFile file(gif);
    if (file.open(QIODevice::ReadOnly)) {
        _movieBytes = file.readAll();
    }
    if (_movieBytes.isEmpty()) {
        return;
    }
    _movieBuffer = new QBuffer(&_movieBytes, this);
    _movieBuffer->open(QIODevice::ReadOnly);
    _movie = new QMovie(_movieBuffer, "gif", this);
    if (_movie->isValid()) {
        const QImage first = QImage::fromData(_movieBytes, "gif");
        if (!first.isNull()) {
            _movie->setScaledSize(first.size().scaled(HEAD_W, HEAD_H, Qt::KeepAspectRatio));
        }
        _headLabel->setWordWrap(false);
        _headLabel->setText(QString());
        _headLabel->setMovie(_movie);
        _movie->start();
    }
}

void MakeTalkingHeadDialog::stopMovie() {
    _headLabel->setMovie(nullptr);
    delete _movie;
    _movie = nullptr;
    delete _movieBuffer;
    _movieBuffer = nullptr;
    _movieBytes.clear();
}

// ---------------------------------------------------------------- the voice

QString MakeTalkingHeadDialog::nextStem() const {
    const QString base = headName().isEmpty() ? QString("line") : headName();
    for (int n = 1; n < 1000; ++n) {
        const QString stem = (base + QString::number(n)).left(8);
        if (std::none_of(_lines.begin(), _lines.end(), [&](const Line& l) { return l.stem == stem; })) {
            return stem;
        }
    }
    return base.left(5) + "999";
}

void MakeTalkingHeadDialog::chooseLine() {
    const QString sound = QtDialogs::openFile(this, "Choose a Recording of One Line",
        "Recordings (*.wav *.mp3 *.ogg *.flac *.m4a);;All Files (*.*)");
    if (sound.isEmpty()) {
        return;
    }
    const QString words = QInputDialog::getText(
        this,
        "The Line's Words",
        "What it says (the lip-sync reads the words by it; leave it empty to go by the sound alone):");
    addLine(sound, words);
}

void MakeTalkingHeadDialog::addLine(const QString& sound, const QString& words) {
    if (_work.isEmpty()) {
        return;
    }
    Line line;
    line.stem = nextStem();
    line.sound = sound;
    line.words = words.trimmed();
    _lines.append(line);
    refreshLines();
    _lineTable->selectRow(lineCount() - 1);
    _tabs->setCurrentWidget(_voiceTab);
    makeLine(lineCount() - 1);
}

void MakeTalkingHeadDialog::makeLine(int row) {
    Line& line = _lines[row];
    line.busy = true;
    line.problem.clear();
    refreshLines();
    updateButtons();
    const QString stem = line.stem;
    _runner->run({ "head-voice", _work, "--stem", stem, "--sound", line.sound, "--words", line.words },
        [this, stem](const ModToolResult& result) {
            const auto it = std::find_if(_lines.begin(), _lines.end(), [&](const Line& l) { return l.stem == stem; });
            if (it == _lines.end()) {
                return; // removed meanwhile
            }
            it->busy = false;
            it->made = result.ok;
            if (!result.ok) {
                it->problem = result.error.section('\n', -1).trimmed();
            } else {
                it->wav = result.json.value("wav").toString();
                it->seconds = result.json.value("seconds").toDouble();
                it->mouths.clear();
                for (const auto& cue : result.json.value("mouths").toArray()) {
                    it->mouths.append({ cue.toArray().at(0).toInt(), cue.toArray().at(1).toInt() });
                }
                readGestures(*it, result.json);
            }
            refreshLines();
            updateButtons();
        });
}

void MakeTalkingHeadDialog::readGestures(Line& line, const QJsonObject& json) {
    line.act = HeadGestures::readSteps(json.value("act"));
    line.lid = HeadGestures::readSteps(json.value("lid"));
    line.cues.clear();
    for (const auto& cue : json.value("cues").toArray()) {
        line.cues.append({ cue.toArray().at(0).toString(), cue.toArray().at(1).toString() });
    }
}

void MakeTalkingHeadDialog::editGestures() {
    const int row = _lineTable->currentRow();
    if (!lineMade(row)) {
        return;
    }
    LineGesturesDialog dialog(_lines[row].stem, _lines[row].cues, this);
    if (dialog.exec() == QDialog::Accepted) {
        setGestures(row, dialog.cues());
    }
}

void MakeTalkingHeadDialog::setGestures(int row, const QList<QPair<QString, QString>>& cues) {
    if (!lineMade(row) || cues == _lines[row].cues) {
        return;
    }
    QJsonArray chosen;
    for (const auto& [sentence, gesture] : cues) {
        chosen.append(QJsonArray{ sentence, gesture });
    }
    const QString stem = _lines[row].stem;
    QSaveFile file(QDir(_work).filePath("voice/" + stem + "_cues.json"));
    QDir(_work).mkpath("voice");
    if (!file.open(QIODevice::WriteOnly) || file.write(QJsonDocument(chosen).toJson()) <= 0 || !file.commit()) {
        setInfo("The gestures could not be saved in " + _work, true);
        return;
    }
    _runner->run({ "head-gestures", _work, "--stem", stem, "--cues", QDir::toNativeSeparators(file.fileName()) },
        [this, stem](const ModToolResult& result) {
            const auto it = std::find_if(_lines.begin(), _lines.end(), [&](const Line& l) { return l.stem == stem; });
            if (it == _lines.end()) {
                return; // removed meanwhile
            }
            if (!result.ok) {
                setInfo("Its gestures are as they were.\n" + result.error, true);
                return;
            }
            readGestures(*it, result.json);
            refreshLines();
            updateButtons();
        });
}

QString MakeTalkingHeadDialog::gesturesOf(int row) const {
    QStringList names;
    if (row >= 0 && row < lineCount()) {
        for (const auto& [sentence, gesture] : _lines[row].cues) {
            names << LineGesturesDialog::nameOf(gesture);
        }
    }
    return names.join(", ");
}

void MakeTalkingHeadDialog::removeLine() {
    const int row = _lineTable->currentRow();
    if (row < 0 || row >= lineCount() || _lines[row].busy) {
        return;
    }
    if (row == _playRow) {
        stopPlaying();
    }
    _lines.removeAt(row);
    refreshLines();
    updateButtons();
}

void MakeTalkingHeadDialog::refreshLines() {
    const int keep = _lineTable->currentRow();
    _lineTable->setRowCount(lineCount());
    for (int r = 0; r < lineCount(); ++r) {
        const Line& l = _lines[r];
        const QString state = l.busy ? QString("making...")
            : l.made                 ? QString("%1 s").arg(l.seconds, 0, 'f', 1)
            : l.problem.isEmpty()    ? QString()
                                     : "not made: " + l.problem;
        const QStringList cells{ l.stem, QFileInfo(l.sound).fileName(), l.words, gesturesOf(r), state };
        for (int c = 0; c < cells.size(); ++c) {
            auto* item = _lineTable->item(r, c);
            if (!item) {
                item = new QTableWidgetItem();
                _lineTable->setItem(r, c, item);
            }
            item->setText(cells[c]);
            item->setToolTip(c == 4 && !l.problem.isEmpty() ? l.problem : cells[c]);
        }
    }
    if (keep >= 0 && keep < lineCount()) {
        _lineTable->selectRow(keep);
    }
}

bool MakeTalkingHeadDialog::lineMade(int row) const {
    return row >= 0 && row < lineCount() && _lines[row].made;
}

int MakeTalkingHeadDialog::mouthAt(int row, int ms) const {
    if (!lineMade(row)) {
        return -1;
    }
    // the last cue at or before the moment (lips.cc: the marker the sound's position has passed)
    int frame = 0;
    for (const auto& [at, mouth] : _lines[row].mouths) {
        if (at > ms) {
            break;
        }
        frame = mouth;
    }
    return frame;
}

void MakeTalkingHeadDialog::playLine() {
    const int row = _lineTable->currentRow();
    if (!lineMade(row)) {
        return;
    }
    stopPlaying();
    stopMovie();
    _playRow = row;
    sound::play(_lines[row].wav);
    _playClock.start();
    _playTimer->start();
    tickPlaying();
}

void MakeTalkingHeadDialog::tickPlaying() {
    if (_playRow < 0 || _playRow >= lineCount()) {
        stopPlaying();
        return;
    }
    const int ms = static_cast<int>(_playClock.elapsed());
    if (ms > static_cast<int>(_lines[_playRow].seconds * 1000) + 150) {
        stopPlaying();
        if (!_rest.isNull()) {
            _headLabel->setPixmap(headPixmap(_rest));
        }
        return;
    }
    const int frame = mouthAt(_playRow, ms);
    if (!_gestures.isEmpty() && frame >= 0) {
        const Line& line = _lines[_playRow];
        _headLabel->setWordWrap(false);
        _headLabel->setPixmap(headPixmap(_gestures.frame(HeadGestures::at(line.act, ms), frame, HeadGestures::at(line.lid, ms))));
        return;
    }
    if (frame >= 0 && frame < _mouths.size() && !_mouths[frame].isNull()) {
        _headLabel->setWordWrap(false);
        _headLabel->setPixmap(headPixmap(_mouths[frame]));
    } else if (_mouths.isEmpty()) {
        _headLabel->setText("Test the head to see its mouths: the sound plays meanwhile.");
    }
}

void MakeTalkingHeadDialog::stopPlaying() {
    if (_playRow >= 0) {
        sound::stop();
    }
    _playTimer->stop();
    _playRow = -1;
}

// ---------------------------------------------------------------- the name, and Make

void MakeTalkingHeadDialog::scheduleNameCheck() {
    _nameOk = false;
    updateButtons();
    _nameTimer->start();
}

void MakeTalkingHeadDialog::checkName() {
    const QString words = QFileInfo(_modelPath).completeBaseName();
    _runner->run({ "head-name", "--name", headName(), "--words", words }, [this](const ModToolResult& result) {
        if (!result.ok) {
            _problemLabel->setText(result.error);
            _nameOk = false;
            updateButtons();
            return;
        }
        if (_nameEdit->text().isEmpty()) {
            _nameEdit->setText(result.json.value("name").toString());
        }
        const QString problem = result.json.value("problem").toString();
        _problemLabel->setText(problem);
        _nameOk = problem.isEmpty() && result.json.value("name").toString() == headName();
        updateButtons();
    });
}

QStringList MakeTalkingHeadDialog::makeArguments() const {
    QStringList args{ _work, "--test-name", _testName, "--name", headName(), "--source", _modelPath, "--lines" };
    for (const Line& l : _lines) {
        if (l.made) {
            args << l.stem;
        }
    }
    return args;
}

void MakeTalkingHeadDialog::make() {
    if (!_makeButton->isEnabled()) {
        return;
    }
    stopPlaying();
    setBusy("Putting the head into your mod...");
    _runner->run(QStringList{ "head-make" } + makeArguments(), [this](const ModToolResult& result) {
        _busy = false;
        if (!result.ok) {
            setInfo("Not made.\n" + result.error, true);
            updateButtons();
            return;
        }
        ++_made;
        const int lines = static_cast<int>(result.json.value("lines").toArray().size());
        _infoLabel->setStyleSheet(ui::theme::styles::statusSuccess());
        _infoLabel->setText(QString("%1 is in your mod: head number %2%3. Tools > Apply New Art puts it in the game.")
                .arg(result.json.value("name").toString())
                .arg(result.json.value("index").toInt())
                .arg(lines ? QString(", with %1 voiced line(s) in sound\\speech\\%2")
                                 .arg(lines)
                                 .arg(result.json.value("name").toString())
                           : QString()));
        _nameEdited = false;
        scheduleNameCheck(); // the name is taken now
        updateButtons();
    });
}

} // namespace geck
