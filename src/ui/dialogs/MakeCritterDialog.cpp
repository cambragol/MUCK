#include "MakeCritterDialog.h"

#include "ui/QtDialogs.h"
#include "ui/dialogs/BodyViewWidget.h"
#include "ui/dialogs/JointMarksWidget.h"
#include "ui/assets/ModToolsRunner.h"
#include "ui/theme/ThemeManager.h"

#include <QBuffer>
#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFormLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QHash>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QLabel>
#include <QLineEdit>
#include <QMovie>
#include <QPixmap>
#include <QPushButton>
#include <QRegularExpression>
#include <QRegularExpressionValidator>
#include <QScrollArea>
#include <QSlider>
#include <QSpinBox>
#include <QTabWidget>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>

namespace geck {

using namespace ui::constants;

namespace {

    constexpr int MARKS_W = 560;
    constexpr int MARKS_H = 430;
    constexpr int BODY_H = 330;
    constexpr int SHEET_W = 600;
    constexpr int NAME_DELAY_MS = 350;

    const QColor PANE_BACKGROUND(40, 36, 30);

    QString joinLines(const QJsonArray& lines) {
        QStringList out;
        for (const auto& line : lines) {
            out << line.toString();
        }
        return out.join('\n');
    }

} // namespace

MakeCritterDialog::MakeCritterDialog(ModToolsRunner* runner, QWidget* parent)
    : QDialog(parent)
    , _runner(runner) {
    setWindowTitle("Make Critter from 3D Model");
    setModal(true);
    setupUI();

    _nameTimer = new QTimer(this);
    _nameTimer->setSingleShot(true);
    _nameTimer->setInterval(NAME_DELAY_MS);
    connect(_nameTimer, &QTimer::timeout, this, &MakeCritterDialog::checkName);

    updateButtons();
}

MakeCritterDialog::~MakeCritterDialog() = default;

void MakeCritterDialog::setupUI() {
    auto* main = new QVBoxLayout(this);
    main->setContentsMargins(ui::theme::spacing::LOOSE, ui::theme::spacing::LOOSE, ui::theme::spacing::LOOSE, ui::theme::spacing::LOOSE);
    main->setSpacing(ui::theme::spacing::LOOSE);

    auto* modelRow = new QHBoxLayout();
    modelRow->addWidget(new QLabel("Model:"));
    _modelEdit = new QLineEdit();
    _modelEdit->setReadOnly(true);
    _modelEdit->setPlaceholderText("A person standing, rigged or not: .glb, .gltf, .fbx, .obj, .dae or .blend");
    modelRow->addWidget(_modelEdit, 1);
    _chooseButton = new QPushButton("Choose...");
    connect(_chooseButton, &QPushButton::clicked, this, &MakeCritterDialog::chooseModel);
    modelRow->addWidget(_chooseButton);
    main->addLayout(modelRow);

    auto* panes = new QHBoxLayout();
    panes->setSpacing(ui::theme::spacing::LOOSE);

    auto* modelBox = new QGroupBox("The model");
    auto* modelLayout = new QVBoxLayout(modelBox);
    _modelTabs = new QTabWidget();
    _modelTabs->setObjectName("modelTabs");
    _modelTabs->addTab(makeShapeTab(), "Shape");
    auto* jointsTab = new QWidget();
    auto* marksLayout = new QVBoxLayout(jointsTab);
    _joints = new JointMarksWidget();
    _joints->setObjectName("jointMarks");
    _joints->setFixedSize(MARKS_W, MARKS_H);
    marksLayout->addWidget(_joints);
    auto* jointRow = new QHBoxLayout();
    _mirrorCheck = new QCheckBox("Left and right together");
    _mirrorCheck->setObjectName("mirrorCheck");
    _mirrorCheck->setChecked(true);
    _mirrorCheck->setToolTip("Moving a joint on one side moves its twin on the other as its mirror image");
    jointRow->addWidget(_mirrorCheck);
    _resetButton = new QPushButton("Back to the Guess");
    _resetButton->setObjectName("resetJointsButton");
    _resetButton->setToolTip("Put every joint back where it was found");
    jointRow->addWidget(_resetButton);
    _jointLabel = new QLabel();
    _jointLabel->setObjectName("jointLabel");
    jointRow->addWidget(_jointLabel, 1);
    marksLayout->addLayout(jointRow);
    auto* hint = new QLabel("Seen from the front and from its right side. Each dot is a joint the skeleton is fitted "
                            "to (red: its left side, blue: its right). <b>Drag a dot</b> to where the joint really is, "
                            "in either view, at any time: the Shape tab is fitted to it again, and Test uses it. "
                            "<b>Turn the mouse wheel</b> over a view to zoom in; drag an empty spot to move about. A "
                            "model with a rig of its own keeps its own weights; one without is bound by where each "
                            "point is.");
    hint->setWordWrap(true);
    hint->setMaximumWidth(MARKS_W);
    marksLayout->addWidget(hint);
    marksLayout->addStretch();
    connect(_joints, &JointMarksWidget::jointsEdited, this, &MakeCritterDialog::jointsMoved);
    connect(_joints, &JointMarksWidget::hovered, _jointLabel, &QLabel::setText);
    connect(_mirrorCheck, &QCheckBox::toggled, _joints, &JointMarksWidget::setMirror);
    connect(_resetButton, &QPushButton::clicked, this, [this]() {
        _joints->setJoints(_guess);
        jointsMoved();
    });
    _modelTabs->addTab(jointsTab, "Joints");
    modelLayout->addWidget(_modelTabs);
    panes->addWidget(modelBox);

    auto* previewBox = new QGroupBox("Test: Fallout 2's own above, the new critter below");
    auto* previewLayout = new QVBoxLayout(previewBox);
    auto* scroll = new QScrollArea();
    scroll->setMinimumSize(SHEET_W + 24, 300);
    scroll->setAlignment(Qt::AlignCenter);
    scroll->setStyleSheet(QString("QScrollArea { background: %1; }").arg(PANE_BACKGROUND.name()));
    auto* inner = new QWidget();
    auto* innerLayout = new QVBoxLayout(inner);
    _sheetLabel = new QLabel("Test shows the sprites here: standing in the six facings, then walking.");
    _sheetLabel->setAlignment(Qt::AlignCenter);
    _sheetLabel->setWordWrap(true);
    _sheetLabel->setStyleSheet("QLabel { color: #ddd; }");
    innerLayout->addWidget(_sheetLabel);
    _walkLabel = new QLabel();
    _walkLabel->setAlignment(Qt::AlignCenter);
    innerLayout->addWidget(_walkLabel);
    innerLayout->addStretch();
    scroll->setWidget(inner);
    scroll->setWidgetResizable(true);
    previewLayout->addWidget(scroll, 1);
    panes->addWidget(previewBox, 1);
    main->addLayout(panes, 1);

    auto* form = new QFormLayout();
    form->setSpacing(SPACING_FORM);

    auto* lookRow = new QHBoxLayout();
    _kindCombo = new QComboBox();
    _kindCombo->setObjectName("kindCombo");
    // the kinds of the mod's kinds.py: each timed to Fallout 2's own sprite of it (its man, its woman, its power armour,
    // its super mutant) and its head and shoulders held to its own kind's
    _kindCombo->addItem("A man", "man");
    _kindCombo->addItem("A woman", "woman");
    _kindCombo->addItem("Power armour", "power");
    _kindCombo->addItem("A super mutant", "mutant");
    _kindCombo->setToolTip("What it is. Its moves and timing are Fallout 2's own man's, woman's, power armour's or "
                           "super mutant's, and its head and shoulders are held to that kind's: a helmet may be "
                           "bigger than a head, a super mutant broader than a man. A super mutant has his own "
                           "weapons only: the sledgehammer, SMG, rifle, flamer, minigun and launcher.");
    lookRow->addWidget(_kindCombo);
    lookRow->addWidget(new QLabel("Height:"));
    _heightSpin = new QSpinBox();
    _heightSpin->setObjectName("heightSpin");
    _heightSpin->setRange(40, 100);
    _heightSpin->setValue(61);
    _heightSpin->setSuffix(" px");
    _heightSpin->setToolTip("How tall it stands in the game. Fallout 2's own: a man or woman about 61 pixels, power "
                            "armour 72, a super mutant 81. It follows what the critter is until you set it.");
    lookRow->addWidget(_heightSpin);
    lookRow->addWidget(new QLabel("Colours:"));
    _colourSpin = new QSpinBox();
    _colourSpin->setObjectName("colourSpin");
    _colourSpin->setRange(0, 100);
    _colourSpin->setSingleStep(25);
    _colourSpin->setValue(100);
    _colourSpin->setSuffix("% toward Fallout 2's");
    _colourSpin->setToolTip("How far the colours are pulled toward Fallout 2's own sprites: each colour keeps its hue, "
                            "its lightest parts are brought down to the lightest of Fallout 2's own people and its "
                            "darker parts kept, and it is made about as colourful as they are. 100%: no lighter than "
                            "they are at their lightest. 0%: the render's own colours.");
    lookRow->addWidget(_colourSpin);
    _previewButton = new QPushButton("Test");
    _previewButton->setObjectName("previewButton");
    _previewButton->setToolTip("Make its sprites from the settings as they are, standing and walking beside Fallout 2's "
                               "own (about two minutes), to see it before Make Critter builds every animation");
    connect(_previewButton, &QPushButton::clicked, this, &MakeCritterDialog::runPreview);
    lookRow->addWidget(_previewButton);
    lookRow->addStretch();
    form->addRow("It is:", lookRow);

    auto* nameRow = new QHBoxLayout();
    _nameEdit = new QLineEdit();
    _nameEdit->setObjectName("nameEdit");
    _nameEdit->setPlaceholderText("what the game calls it, e.g. Vault Dweller");
    nameRow->addWidget(_nameEdit, 1);
    nameRow->addWidget(new QLabel("Sprite name:"));
    _baseEdit = new QLineEdit();
    _baseEdit->setObjectName("baseEdit");
    _baseEdit->setMaxLength(6);
    _baseEdit->setValidator(new QRegularExpressionValidator(QRegularExpression("[a-z][a-z0-9]{0,5}"), _baseEdit));
    _baseEdit->setPlaceholderText("6 letters");
    _baseEdit->setToolTip("The sprites' file names: this plus the animation's two letters (hmvalt + aa: hmvaltaa.frm)");
    _baseEdit->setMaximumWidth(110);
    nameRow->addWidget(_baseEdit);
    form->addRow("Name:", nameRow);

    _problemLabel = new QLabel();
    _problemLabel->setStyleSheet(ui::theme::styles::statusError());
    _problemLabel->setWordWrap(true);
    form->addRow(QString(), _problemLabel);
    main->addLayout(form);

    _infoLabel = new QLabel();
    _infoLabel->setObjectName("infoLabel");
    _infoLabel->setWordWrap(true);
    _infoLabel->setStyleSheet(ui::theme::styles::statusInfo());
    main->addWidget(_infoLabel);

    auto* note = new QLabel("Make Critter builds every animation (each weapon, the deaths) in a window of its own: "
                            "about half an hour. When it says FINISHED, Tools > Apply New Art puts the critter in the "
                            "game and in the critter palette.");
    note->setWordWrap(true);
    main->addWidget(note);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close);
    _makeButton = buttons->addButton("Make Critter", QDialogButtonBox::ActionRole);
    _makeButton->setObjectName("makeButton");
    connect(_makeButton, &QPushButton::clicked, this, &MakeCritterDialog::make);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    main->addWidget(buttons);

    connect(_kindCombo, &QComboBox::currentIndexChanged, this, [this]() {
        if (!_baseEdited) {
            _baseEdit->clear(); // a new suggestion: hm..., hf..., hp... or ma...
        }
        if (!_heightEdited) { // Fallout 2's own height for that kind
            static const QHash<QString, int> HEIGHT{ { "man", 61 }, { "woman", 61 }, { "power", 72 }, { "mutant", 81 } };
            _settingHeight = true;
            _heightSpin->setValue(HEIGHT.value(_kindCombo->currentData().toString(), 61));
            _settingHeight = false;
        }
        scheduleNameCheck();
        settingsChanged();
        requestShape(); // its head, shoulders and arms are held to its own kind's
    });
    connect(_heightSpin, &QSpinBox::valueChanged, this, [this]() {
        if (!_settingHeight) {
            _heightEdited = true;
        }
    });
    for (QSpinBox* spin : { _heightSpin, _colourSpin }) {
        connect(spin, &QSpinBox::valueChanged, this, [this]() { settingsChanged(); });
    }
    connect(_nameEdit, &QLineEdit::textEdited, this, [this]() {
        if (!_baseEdited) {
            _baseEdit->clear();
        }
        scheduleNameCheck();
    });
    connect(_baseEdit, &QLineEdit::textEdited, this, [this]() {
        _baseEdited = !_baseEdit->text().isEmpty();
        scheduleNameCheck();
    });

    resize(1260, 860);
}

const QList<MakeCritterDialog::ShapeSetting>& MakeCritterDialog::shapeSettings() {
    // critter.py's SETTINGS, in limbs.py's ranges; strong: limbs.STRONG, Fallout 2's tribal man, with the shoulders
    // the dialog gives where critter.py --strong lets them stand as the model has them
    static const QList<ShapeSetting> SETTINGS{
        { "shoulders", "Shoulders", 80, 150, 110,
            "How far apart its shoulders stand. 100%: where the model has them, no further apart than its kind's (a "
            "man's at most 0.24 of his height). Fallout 2's own man is broad in the shoulder." },
        { "width", "Width", 80, 140, 100,
            "How wide the whole body is from side to side: its trunk, its arms and its legs, with its shoulders and "
            "hips moved apart to match. Front to back it stays as deep as it is, and its head, hands and feet keep "
            "their size." },
        { "chest", "Chest", 80, 130, 108, "How wide its chest is at the armpits, narrowing to nothing at the waist." },
        { "waist", "Waist", 70, 130, 88,
            "How wide its waist is from side to side (front to back half as much), between the hips and the ribs." },
        { "belly", "Belly", 0, 150, 20,
            "How far its belly stands out past a straight line from its chest to its groin. 0%: no further than that "
            "line, a flat belly." },
        { "arms", "Arms", 80, 160, 136, "How thick its arms are at the biceps, the shoulder's cap and the forearm with them." },
        { "head", "Head", 70, 130, 100,
            "Its head's size. 100%: as big as its kind's may be (a man's no bigger than New Vegas's people's)." },
        { "tone", "Skin", 60, 140, 100,
            "How light or dark its skin is. 100%: as the colours are pulled toward Fallout 2's people's skin; lower "
            "is darker, higher is lighter. Leather and khaki go with it: to the colours they are all skin's." },
    };
    return SETTINGS;
}

int MakeCritterDialog::shapeValue(const QString& name) const {
    const QSlider* slider = _shapeSliders.value(name);
    return slider ? slider->value() : 100;
}

void MakeCritterDialog::setShapeValue(const QString& name, int percent) {
    if (QSlider* slider = _shapeSliders.value(name)) {
        slider->setValue(percent);
    }
}

QWidget* MakeCritterDialog::makeShapeTab() {
    auto* tab = new QWidget();
    auto* layout = new QVBoxLayout(tab);
    _body = new BodyViewWidget();
    _body->setObjectName("bodyView");
    _body->setFixedSize(MARKS_W, BODY_H);
    layout->addWidget(_body);
    auto* grid = new QGridLayout();
    grid->setHorizontalSpacing(ui::theme::spacing::NORMAL);
    int i = 0;
    for (const ShapeSetting& s : shapeSettings()) {
        const QString name = s.name;
        auto* label = new QLabel(QString(s.label) + ":");
        auto* slider = new QSlider(Qt::Horizontal);
        slider->setObjectName("shape_" + name);
        slider->setRange(s.lo, s.hi);
        slider->setValue(100);
        slider->setSingleStep(1);
        slider->setPageStep(5);
        slider->setToolTip(s.tip);
        label->setToolTip(s.tip);
        auto* value = new QLabel("100%");
        value->setObjectName("shapeValue_" + name);
        value->setMinimumWidth(40);
        const int row = i / 2;
        const int col = (i % 2) * 3;
        grid->addWidget(label, row, col);
        grid->addWidget(slider, row, col + 1);
        grid->addWidget(value, row, col + 2);
        _shapeSliders.insert(name, slider);
        _shapeValues.insert(name, value);
        connect(slider, &QSlider::valueChanged, this, [this, name](int percent) {
            _shapeValues.value(name)->setText(QString("%1%").arg(percent));
            _body->setSetting(name, percent / 100.0);
            settingsChanged();
        });
        ++i;
    }
    grid->setColumnStretch(1, 1);
    grid->setColumnStretch(4, 1);
    layout->addLayout(grid);
    auto* buttons = new QHBoxLayout();
    auto* strong = new QPushButton("Strong");
    strong->setObjectName("strongButton");
    QStringList strongSays;
    for (const ShapeSetting& s : shapeSettings()) {
        if (s.strong != 100) {
            strongSays << QString("%1 %2%").arg(QString(s.label).toLower()).arg(s.strong);
        }
    }
    strong->setToolTip("Fallout 2's tribal man's build: " + strongSays.join(", "));
    connect(strong, &QPushButton::clicked, this, [this]() {
        for (const ShapeSetting& s : shapeSettings()) {
            setShapeValue(s.name, s.strong);
        }
    });
    auto* asModel = new QPushButton("As the Model Is");
    asModel->setObjectName("asModelButton");
    asModel->setToolTip("Every slider back to 100%");
    connect(asModel, &QPushButton::clicked, this, [this]() {
        for (const ShapeSetting& s : shapeSettings()) {
            setShapeValue(s.name, 100);
        }
    });
    _shapeLabel = new QLabel();
    _shapeLabel->setObjectName("shapeLabel");
    _shapeLabel->setWordWrap(true);
    buttons->addWidget(strong);
    buttons->addWidget(asModel);
    buttons->addWidget(_shapeLabel, 1);
    layout->addLayout(buttons);
    auto* hint = new QLabel("<b>Drag the body</b> to turn it. Each slider reshapes it here at once, near enough to "
                            "judge by; <b>Test</b> makes the real sprites from them, standing and walking beside "
                            "Fallout 2's own, before Make Critter builds every animation.");
    hint->setWordWrap(true);
    hint->setMaximumWidth(MARKS_W);
    layout->addWidget(hint);
    layout->addStretch();
    return tab;
}

void MakeCritterDialog::settingsChanged() {
    ++_settingsSerial;
    _previewOk = false;
    updateButtons();
}

void MakeCritterDialog::setBusy(const QString& text) {
    _busy = true;
    setInfo(text);
    updateButtons();
}

void MakeCritterDialog::setInfo(const QString& text, bool error) {
    _infoLabel->setStyleSheet(error ? ui::theme::styles::statusError() : ui::theme::styles::statusInfo());
    _infoLabel->setText(text);
}

void MakeCritterDialog::chooseModel() {
    const QString path = QtDialogs::openFile(this, "Choose a 3D Model of a Person",
        "3D models (*.glb *.gltf *.fbx *.obj *.dae *.blend);;All Files (*.*)");
    if (!path.isEmpty()) {
        loadModel(path);
    }
}

void MakeCritterDialog::loadModel(const QString& path) {
    if (_busy || _shaping) {
        return;
    }
    _modelPath = path;
    _work.clear();
    _previewOk = false;
    _jointsMoved = false;
    _shapeStale = false;
    _previewQueued = false;
    _guess.clear();
    _joints->clear();
    _body->clear();
    _modelEdit->setText(QDir::toNativeSeparators(path));
    // the file's name is offered as the critter's when it reads as one (an AI model's is a string of hex)
    const QString stem = QFileInfo(path).completeBaseName().replace('_', ' ').simplified();
    if (_nameEdit->text().isEmpty() && QRegularExpression("^[A-Za-z][A-Za-z '-]{1,29}$").match(stem).hasMatch()) {
        _nameEdit->setText(stem);
        scheduleNameCheck();
    }
    setBusy("Reading the model and finding its joints...");
    _runner->run({ "critter-load", path }, [this](const ModToolResult& result) { showLoaded(result); });
}

void MakeCritterDialog::showLoaded(const ModToolResult& result) {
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
    _joints->setBones(bones);
    _joints->setLabels(labels);
    _joints->setModel(QImage(result.json.value("front").toString()), QImage(result.json.value("side").toString()), frame);
    _joints->setJoints(_guess);
    QString text = result.json.value("rigged").toBool()
        ? QString("Read with its own rig: its own weights are kept.")
        : QString("Read with no rig of its own (%1): it is bound by where each point is.")
              .arg(result.json.value("pose").toString());
    const QString notes = joinLines(result.json.value("notes").toArray());
    if (!notes.isEmpty()) {
        text += "\n" + notes;
    }
    setInfo(text + "\nFitting the body, then making the Test sprites (about two minutes)...");
    _previewQueued = true; // Test runs by itself once the body is fitted
    runShape();
}

QStringList MakeCritterDialog::previewArguments() const {
    QStringList args{ _work, "--height", QString::number(_heightSpin->value()), "--kind",
        _kindCombo->currentData().toString(), "--strength", QString::number(_colourSpin->value() / 100.0) };
    // the body's build is the Test's: Make Critter builds the body the last Test put on the rigging; 100% sends nothing
    for (const ShapeSetting& s : shapeSettings()) {
        const int percent = shapeValue(s.name);
        if (percent != 100) {
            args << QString("--%1").arg(s.name) << QString::number(percent / 100.0);
        }
    }
    if (_jointsMoved) {
        args << "--joints" << jointsFile();
    }
    return args;
}

QString MakeCritterDialog::jointsFile() const {
    return QDir::toNativeSeparators(QDir(_work).filePath("joints_moved.json"));
}

bool MakeCritterDialog::writeJoints() {
    QJsonObject out;
    const auto& joints = _joints->joints();
    for (auto it = joints.constBegin(); it != joints.constEnd(); ++it) {
        out.insert(it.key(), QJsonArray{ it.value().x(), it.value().y(), it.value().z() });
    }
    QSaveFile file(jointsFile());
    return file.open(QIODevice::WriteOnly) && file.write(QJsonDocument(out).toJson()) > 0 && file.commit();
}

void MakeCritterDialog::jointsMoved() {
    _jointsMoved = true;
    ++_jointsSerial;
    _previewOk = false;
    setInfo(_busy ? "A joint was moved. The Test being made now is of the joints as they were: when it is "
                    "done, press Test again."
                  : "A joint was moved: the Shape tab is fitted to it again, and Test makes the sprites from it.");
    updateButtons();
    requestShape();
}

void MakeCritterDialog::requestShape() {
    if (_work.isEmpty()) {
        return;
    }
    if (_busy || _shaping) { // the tools write the same folder: once what is running is done
        _shapeStale = true;
        return;
    }
    runShape();
}

void MakeCritterDialog::runShape() {
    if (_jointsMoved && !writeJoints()) {
        setInfo("The joints could not be saved to " + jointsFile(), true);
        _previewQueued = false;
        updateButtons();
        return;
    }
    _shaping = true;
    _shapeStale = false;
    _shapeLabel->setText("Fitting the body...");
    updateButtons();
    QStringList args{ "critter-shape", _work, "--kind", _kindCombo->currentData().toString() };
    if (_jointsMoved) {
        args << "--joints" << jointsFile();
    }
    _runner->run(args, [this](const ModToolResult& result) { showShape(result); });
}

void MakeCritterDialog::showShape(const ModToolResult& result) {
    _shaping = false;
    if (!result.ok) {
        _body->clear();
        _shapeLabel->setText("No Shape view: " + result.error.section('\n', -1).trimmed());
    } else {
        QStringList names;
        for (const auto& s : result.json.value("settings").toArray()) {
            names << s.toObject().value("name").toString();
        }
        const bool read = _body->load(result.json.value("bin").toString(), result.json.value("points").toInt(),
            result.json.value("triangles").toInt(), names);
        _shapeLabel->setText(read ? QString() : QString("No Shape view: its file could not be read."));
    }
    afterRun();
}

void MakeCritterDialog::afterRun() {
    // what waited for the run that has just ended: the body fitted again (the joints or the kind changed), then Test
    if (!_busy && !_shaping && _shapeStale) {
        runShape();
        return;
    }
    if (!_busy && !_shaping && _previewQueued) {
        _previewQueued = false;
        startPreview();
        return;
    }
    updateButtons();
}

void MakeCritterDialog::runPreview() {
    if (_busy || _work.isEmpty()) {
        return;
    }
    if (_shaping) { // the body is being fitted: Test runs after it
        _previewQueued = true;
        updateButtons();
        return;
    }
    startPreview();
}

void MakeCritterDialog::startPreview() {
    if (_jointsMoved && !writeJoints()) {
        setInfo("The joints could not be saved to " + jointsFile(), true);
        return;
    }
    _previewSerial = _jointsSerial;
    _previewSettings = _settingsSerial;
    setBusy("Making the Test sprites: the body on the rigging, standing and walking (about two minutes). "
            "The sliders, the body and the dots can be moved meanwhile.");
    _runner->run(QStringList{ "critter-preview" } + previewArguments(),
        [this](const ModToolResult& result) { showPreview(result); });
}

void MakeCritterDialog::showPreview(const ModToolResult& result) {
    _busy = false;
    _previewOk = result.ok;
    if (!result.ok) {
        setInfo("No Test sprites.\n" + result.error, true);
        afterRun();
        return;
    }
    _sheet = QImage(result.json.value("sheet").toString()); // QImage: no pixmap cache to go stale
    if (!_sheet.isNull()) {
        _sheetLabel->setWordWrap(false); // a word-wrapping label gives a picture no height
        _sheetLabel->setText(QString());
        _sheetLabel->setPixmap(QPixmap::fromImage(_sheet.scaledToWidth(SHEET_W, Qt::FastTransformation)));
    }
    // The walk is read whole and played from memory. Played from its file, the file stayed open for as long as
    // it showed, and the next preview, which clears the last one away first, was refused it by Windows.
    stopWalk();
    QFile walkFile(result.json.value("walk").toString());
    if (walkFile.open(QIODevice::ReadOnly)) {
        _walkBytes = walkFile.readAll();
        walkFile.close();
    }
    if (!_walkBytes.isEmpty()) {
        _walkBuffer = new QBuffer(&_walkBytes, this);
        _walkBuffer->open(QIODevice::ReadOnly);
        _walk = new QMovie(_walkBuffer, "gif", this);
        if (_walk->isValid()) {
            const QImage first = QImage::fromData(_walkBytes, "gif");
            if (!first.isNull()) {
                _walk->setScaledSize(QSize(SHEET_W, first.height() * SHEET_W / std::max(1, first.width())));
            }
            _walkLabel->setMovie(_walk);
            _walk->start();
        }
    }
    if (_jointsSerial != _previewSerial) {
        // a dot was dragged while this was being made: it shows the joints as they were
        _previewOk = false;
        setInfo("This Test is of the joints as they were before you moved them: press Test to see them as they "
                "are now.");
    } else if (_settingsSerial != _previewSettings) {
        // the height, the colours, the build or the sex was changed while this was being made
        _previewOk = false;
        setInfo("This Test is of the settings as they were when it was asked for: press Test to see them as they "
                "are now.");
    } else {
        setInfo(QString("The Test sprites are %1 px tall. Make Critter builds every animation the same way.")
                .arg(_heightSpin->value()));
    }
    afterRun();
}

void MakeCritterDialog::stopWalk() {
    _walkLabel->setMovie(nullptr);
    delete _walk;
    _walk = nullptr;
    delete _walkBuffer;
    _walkBuffer = nullptr;
    _walkBytes.clear();
}

void MakeCritterDialog::scheduleNameCheck() {
    _nameOk = false;
    updateButtons();
    _nameTimer->start();
}

void MakeCritterDialog::checkName() {
    _runner->run({ "critter-name", "--name", _nameEdit->text().trimmed(), "--base", _baseEdit->text(), "--kind",
                     _kindCombo->currentData().toString() },
        [this](const ModToolResult& result) {
            if (!result.ok) {
                _problemLabel->setText(result.error);
                _nameOk = false;
                updateButtons();
                return;
            }
            if (_baseEdit->text().isEmpty()) {
                _baseEdit->setText(result.json.value("base").toString());
            }
            QStringList problems;
            for (const char* key : { "problem", "name_problem" }) {
                const QString problem = result.json.value(key).toString();
                if (!problem.isEmpty()) {
                    problems << problem;
                }
            }
            _problemLabel->setText(problems.join(' '));
            _nameOk = problems.isEmpty() && !_nameEdit->text().trimmed().isEmpty() && !_baseEdit->text().isEmpty();
            updateButtons();
        });
}

QStringList MakeCritterDialog::makeArguments() const {
    QStringList args{ _work, _baseEdit->text(), _nameEdit->text().trimmed(), "--height",
        QString::number(_heightSpin->value()), "--kind", _kindCombo->currentData().toString(), "--strength",
        QString::number(_colourSpin->value() / 100.0) };
    // the skin's tone is the colours': Make recolours every sprite as Test did (the body's build is the last Test's)
    if (shapeValue("tone") != 100) {
        args << "--tone" << QString::number(shapeValue("tone") / 100.0);
    }
    return args;
}

void MakeCritterDialog::updateButtons() {
    _chooseButton->setEnabled(!_busy && !_shaping);
    _previewButton->setEnabled(!_busy && !_previewQueued && !_work.isEmpty());
    _joints->setEnabled(!_work.isEmpty()); // also while a preview is being made: it takes a minute or two
    _resetButton->setEnabled(_jointsMoved && !_work.isEmpty());
    const bool ready = !_busy && !_shaping && !_previewQueued && _previewOk && _nameOk;
    _makeButton->setEnabled(ready);
    QString why;
    if (!_busy && !_work.isEmpty()) {
        if (!_previewOk) {
            why = "Still needed: a Test with these settings";
        } else if (!_nameOk) {
            why = "Still needed: a name and a free sprite name";
        }
    }
    _makeButton->setToolTip(why);
}

void MakeCritterDialog::make() {
    if (!_makeButton->isEnabled()) {
        return;
    }
    QString error;
    if (!_runner->startInConsole(QStringList{ "critter-make" } + makeArguments(), &error)) {
        QtDialogs::showWarning(this, "Make Critter", error);
        return;
    }
    ++_started;
    _infoLabel->setStyleSheet(ui::theme::styles::statusSuccess());
    _infoLabel->setText(QString("Building %1 (%2) in its own window: about half an hour. When it says FINISHED, "
                                "Tools > Apply New Art puts it in the game and the critter palette.")
            .arg(_nameEdit->text().trimmed(), _baseEdit->text()));
    _nameEdit->clear();
    _baseEdit->clear();
    _baseEdited = false;
    _nameOk = false;
    updateButtons();
}

} // namespace geck
