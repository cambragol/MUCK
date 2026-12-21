#include "DialogueEditorDialog.h"

#include "ui/QtDialogs.h"
#include "ui/assets/ModToolsRunner.h"
#include "ui/dialogs/DialogueScreenWidget.h"
#include "ui/dialogs/HeadFramingDialog.h"
#include "ui/dialogs/SoundPlayback.h"
#include "ui/theme/ThemeManager.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QPushButton>
#include <QRandomGenerator>
#include <QSaveFile>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>

namespace geck {

using namespace ui::constants;

namespace {

    constexpr int TICK_MS = 100; ///< the engine plays a head at 10 frames a second
    constexpr int HEAD_W = 388;
    constexpr int HEAD_H = 200;
    constexpr int PANEL_W = 360;

    QString nullable(const QJsonValue& v) {
        return v.isNull() || v.isUndefined() ? QString() : v.toString();
    }

    QJsonValue orNull(const QString& s) {
        return s.isEmpty() ? QJsonValue(QJsonValue::Null) : QJsonValue(s);
    }

    QString firstWords(const QString& text) {
        const QString t = text.simplified();
        return t.size() > 48 ? t.left(46) + "..." : t;
    }

} // namespace

// Keep the default constructor call simple, and pass Where only when needed.
DialogueEditorDialog::DialogueEditorDialog(ModToolsRunner* runner, const QString& script,
    const QString& critterName, quint32 fid, QWidget* parent)
    : DialogueEditorDialog(runner, script, critterName, fid, parent, Where{}) {
}

DialogueEditorDialog::DialogueEditorDialog(ModToolsRunner* runner, const QString& script, const QString& critterName,
    quint32 fid, QWidget* parent, const Where& where)
    : QDialog(parent)
    , _runner(runner)
    , _script(script)
    , _critterName(critterName)
    , _fid(fid) {
    setWindowTitle(critterName.isEmpty() ? QString("Dialogue") : QString("Dialogue: %1").arg(critterName));
    setModal(true);
    setupUI();
    _ticker = new QTimer(this);
    _ticker->setInterval(TICK_MS);
    connect(_ticker, &QTimer::timeout, this, &DialogueEditorDialog::tick);
    _ticker->start();
    setInfo("Reading the conversation...");
    QStringList args{ "dialogue-open", "--script", script, "--name", critterName };
    if (fid != 0) {
        args << "--fid" << QString("0x%1").arg(fid, 8, 16, QChar('0'));
    }
    if (where.pid != 0) {
        args << "--pid" << QString("0x%1").arg(where.pid, 8, 16, QChar('0')) << "--map" << where.map
             << "--tile" << QString::number(where.tile) << "--elev" << QString::number(where.elevation);
    }
    _runner->run(args, [this](const ModToolResult& result) { showOpened(result); });
}

DialogueEditorDialog::~DialogueEditorDialog() {
    sound::stop();
}

// ---------------------------------------------------------------- the window

void DialogueEditorDialog::setupUI() {
    auto* main = new QHBoxLayout(this);
    main->setContentsMargins(ui::theme::spacing::LOOSE, ui::theme::spacing::LOOSE, ui::theme::spacing::LOOSE, ui::theme::spacing::LOOSE);
    main->setSpacing(ui::theme::spacing::LOOSE);
    auto* left = new QVBoxLayout();
    _screen = new DialogueScreenWidget();
    _screen->setObjectName("dialogueScreen");
    _screen->setToolTip("Click an option to follow it, as the player does. Right-click an option to change it; "
                        "double-click the reply to change its words.");
    left->addWidget(_screen, 1);
    _infoLabel = new QLabel();
    _infoLabel->setObjectName("infoLabel");
    _infoLabel->setWordWrap(true);
    left->addWidget(_infoLabel);
    main->addLayout(left, 1);

    auto* panel = new QVBoxLayout();
    auto* look = new QFormLayout();
    _headCombo = new QComboBox();
    _headCombo->setObjectName("headCombo");
    _headCombo->setToolTip("The talking head the player sees. With none, the game shows the critter on the map, "
                           "over the plain dialogue box.");
    look->addRow("Talking head:", _headCombo);
    _sizeHeadButton = new QPushButton("Adjust Head...");
    _sizeHeadButton->setObjectName("sizeHeadButton");
    _sizeHeadButton->setToolTip("Make the head larger or smaller and move it in the window, so it lines up and the edge the "
                                "model was cut at doesn't show, hold its glasses still, set its teeth behind its lips, turn "
                                "its skin to clay and colour its eyes. For a head made with Make Talking Head: it is rendered again");
    connect(_sizeHeadButton, &QPushButton::clicked, this, &DialogueEditorDialog::sizeHead);
    look->addRow(QString(), _sizeHeadButton);
    _backdropCombo = new QComboBox();
    _backdropCombo->setObjectName("backdropCombo");
    _backdropCombo->setToolTip("What is behind the head (art\\backgrnd)");
    look->addRow("Backdrop:", _backdropCombo);
    panel->addLayout(look);

    auto* repliesBox = new QGroupBox("Replies");
    auto* repliesLayout = new QVBoxLayout(repliesBox);
    _nodeList = new QListWidget();
    _nodeList->setObjectName("nodeList");
    _nodeList->setToolTip("Every reply of the conversation: pick one to see it. The talk starts at start.");
    repliesLayout->addWidget(_nodeList, 1);
    auto* replyButtons = new QHBoxLayout();
    _newReplyButton = new QPushButton("New Reply");
    _newReplyButton->setObjectName("newReplyButton");
    _removeReplyButton = new QPushButton("Remove Reply");
    _removeReplyButton->setObjectName("removeReplyButton");
    replyButtons->addWidget(_newReplyButton);
    replyButtons->addWidget(_removeReplyButton);
    repliesLayout->addLayout(replyButtons);
    panel->addWidget(repliesBox, 1);

    auto* thisBox = new QGroupBox("This reply");
    auto* thisLayout = new QFormLayout(thisBox);
    _moodCombo = new QComboBox();
    _moodCombo->setObjectName("moodCombo");
    _moodCombo->addItem("Unchanged", QString());
    _moodCombo->addItem("Toward good", QString("good"));
    _moodCombo->addItem("Toward bad", QString("bad"));
    _moodCombo->setToolTip("The head's mood moves one step that way as the NPC says this, as a good or bad option "
                           "moves it (dialogue_reaction)");
    thisLayout->addRow("Its mood:", _moodCombo);
    auto* voiceRow = new QHBoxLayout();
    _voiceCombo = new QComboBox();
    _voiceCombo->setObjectName("voiceCombo");
    _voiceCombo->setToolTip("A voiced line of the head's (Make Talking Head makes them): the NPC says this one aloud, "
                            "its mouth moving, and its words should be the reply's");
    _playButton = new QPushButton("Play");
    _playButton->setObjectName("playButton");
    voiceRow->addWidget(_voiceCombo, 1);
    voiceRow->addWidget(_playButton);
    _addVoiceButton = new QPushButton("Add Voice...");
    _addVoiceButton->setObjectName("addVoiceButton");
    _addVoiceButton->setToolTip("A recording of this reply (.wav; .mp3, .ogg and the rest where ffmpeg is installed) made the head's "
                                "voiced line, its lip-sync and gestures read from the sound and the reply's words. For a head of "
                                "your mod's own");
    voiceRow->addWidget(_addVoiceButton);
    connect(_addVoiceButton, &QPushButton::clicked, this, &DialogueEditorDialog::chooseVoice);
    thisLayout->addRow("Voice:", voiceRow);
    _addOptionButton = new QPushButton("Add Option...");
    _addOptionButton->setObjectName("addOptionButton");
    thisLayout->addRow(QString(), _addOptionButton);
    _noteLabel = new QLabel();
    _noteLabel->setObjectName("noteLabel");
    _noteLabel->setWordWrap(true);
    _noteLabel->setStyleSheet(ui::theme::styles::mutedText());
    thisLayout->addRow(_noteLabel);
    panel->addWidget(thisBox);

    _lowCheck = new QCheckBox("A player of low Intelligence (3 or less)");
    _lowCheck->setObjectName("lowCheck");
    _lowCheck->setToolTip("Such a player sees the low-Intelligence options, and only those");
    panel->addWidget(_lowCheck);
    _restartButton = new QPushButton("Start Again");
    _restartButton->setObjectName("restartButton");
    _restartButton->setToolTip("Back to the start, the head's mood neutral");
    panel->addWidget(_restartButton);
    auto* hint = new QLabel("Click an option to follow it as the player. Right-click an option to change its words, "
                            "where it goes and its mood (blue: good, red: bad, as the Empathy perk shows them). "
                            "Double-click the reply to change it.");
    hint->setWordWrap(true);
    panel->addWidget(hint);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close);
    _saveButton = buttons->addButton("Save", QDialogButtonBox::ActionRole);
    _saveButton->setObjectName("saveButton");
    _saveButton->setToolTip("Write the conversation into the mod's dialogue file, make its script and compile it; "
                            "the critter is given it on the map");
    panel->addWidget(buttons);
    auto* panelWidget = new QWidget();
    panelWidget->setLayout(panel);
    panelWidget->setFixedWidth(PANEL_W);
    main->addWidget(panelWidget);

    connect(_screen, &DialogueScreenWidget::optionClicked, this, &DialogueEditorDialog::chooseOption);
    connect(_screen, &DialogueScreenWidget::optionMenuRequested, this, &DialogueEditorDialog::optionMenu);
    connect(_screen, &DialogueScreenWidget::replyDoubleClicked, this, &DialogueEditorDialog::editReply);
    connect(_screen, &DialogueScreenWidget::replyMenuRequested, this, [this]() { editReply(); });
    connect(_nodeList, &QListWidget::currentRowChanged, this, [this](int row) {
        if (!_settingPanel && row >= 0 && row < _nodes.size()) {
            goTo(_nodes[row].name);
        }
    });
    connect(_newReplyButton, &QPushButton::clicked, this, [this]() {
        bool ok = false;
        const QString text = QInputDialog::getMultiLineText(this, "New Reply", "What the NPC says:", QString(), &ok);
        if (ok && !text.trimmed().isEmpty()) {
            goTo(addReply(text));
        }
    });
    connect(_removeReplyButton, &QPushButton::clicked, this, &DialogueEditorDialog::removeReply);
    connect(_moodCombo, &QComboBox::currentIndexChanged, this, [this]() {
        if (!_settingPanel) {
            setReplyMood(_moodCombo->currentData().toString());
        }
    });
    connect(_voiceCombo, &QComboBox::currentIndexChanged, this, [this]() {
        if (!_settingPanel) {
            setReplyVoice(_voiceCombo->currentData().toString());
        }
    });
    connect(_playButton, &QPushButton::clicked, this, &DialogueEditorDialog::playVoice);
    connect(_addOptionButton, &QPushButton::clicked, this, [this]() { editOption(-1); });
    connect(_lowCheck, &QCheckBox::toggled, this, &DialogueEditorDialog::setLowIntelligence);
    connect(_restartButton, &QPushButton::clicked, this, &DialogueEditorDialog::restart);
    connect(_headCombo, &QComboBox::currentIndexChanged, this, [this]() {
        if (!_settingPanel) {
            setHead(_headCombo->currentData().toInt());
        }
    });
    connect(_backdropCombo, &QComboBox::currentIndexChanged, this, [this]() {
        if (!_settingPanel) {
            _bgExpr = QString::number(_backdropCombo->currentData().toInt());
            loadHead();
        }
    });
    connect(_saveButton, &QPushButton::clicked, this, &DialogueEditorDialog::save);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    resize(640 + PANEL_W + 60, 600);
}

void DialogueEditorDialog::setInfo(const QString& text, bool error) {
    _infoLabel->setStyleSheet(error ? ui::theme::styles::statusError() : ui::theme::styles::statusInfo());
    _infoLabel->setText(text);
}

// ---------------------------------------------------------------- reading it

void DialogueEditorDialog::showOpened(const ModToolResult& result) {
    if (!result.ok) {
        setInfo("The conversation could not be opened.\n" + result.error, true);
        _saveButton->setEnabled(false);
        return;
    }
    const QJsonObject art = result.json.value("art").toObject();
    const QJsonObject fontInfo = art.value("font").toObject();
    DialogueScreenWidget::Font font;
    font.sheet = QImage(fontInfo.value("sheet").toString());
    font.cellWidth = fontInfo.value("cell_width").toInt();
    font.maxHeight = fontInfo.value("max_height").toInt();
    font.letterSpacing = fontInfo.value("letter_spacing").toInt();
    font.wordSpacing = fontInfo.value("word_spacing").toInt();
    font.lineSpacing = fontInfo.value("line_spacing").toInt();
    for (const auto& w : fontInfo.value("widths").toArray()) {
        font.widths << w.toInt();
    }
    QHash<QString, QColor> colors;
    const QJsonObject colorInfo = art.value("colors").toObject();
    for (auto it = colorInfo.constBegin(); it != colorInfo.constEnd(); ++it) {
        const QJsonArray c = it.value().toArray();
        colors.insert(it.key(), QColor(c.at(0).toInt(), c.at(1).toInt(), c.at(2).toInt()));
    }
    _screenArt = QImage(art.value("screen").toString());
    _screen->setArt(_screenArt, font, colors);
    if (result.json.contains("critter") && !result.json.value("critter").isNull()) {
        _screen->setCritter(QImage(result.json.value("critter").toString()));
    }

    _new = result.json.value("new").toBool();
    _readOnly = result.json.value("read_only").toBool();
    _byProto = result.json.value("by_proto").toBool();
    _script = result.json.value("script").toString();
    const QJsonObject model = result.json.value("model").toObject();
    _file = model.value("file").toString();
    _headExpr = model.value("head").toObject().value("expr").toString("-1");
    _bgExpr = model.value("head").toObject().value("bg").toString("-1");
    _nodes.clear();
    for (const auto& v : model.value("nodes").toArray()) {
        const QJsonObject o = v.toObject();
        Node n;
        n.name = o.value("name").toString();
        n.hasSay = !o.value("say").isNull();
        n.say = nullable(o.value("say"));
        n.mood = nullable(o.value("mood"));
        n.voice = nullable(o.value("voice"));
        n.routes = o.value("routes").toArray();
        n.code = o.value("code").toBool();
        for (const auto& ov : o.value("options").toArray()) {
            const QJsonObject oo = ov.toObject();
            n.options << Option{ oo.value("text").toString(), oo.value("target").toString(), nullable(oo.value("mood")),
                nullable(oo.value("cond")), oo.value("act").toString(), oo.value("low").toBool() };
        }
        _nodes << n;
    }
    _heads.clear();
    for (const auto& h : result.json.value("heads").toArray()) {
        _heads << QPair<int, QString>{ h.toObject().value("index").toInt(), h.toObject().value("name").toString() };
    }
    _backdrops.clear();
    for (const auto& b : result.json.value("backdrops").toArray()) {
        _backdrops << QPair<int, QString>{ b.toObject().value("index").toInt(), b.toObject().value("name").toString() };
    }
    _settingPanel = true;
    _headCombo->clear();
    _headCombo->addItem("None: the plain dialogue box", -1);
    for (const auto& [index, name] : _heads) {
        _headCombo->addItem(QString("%1  %2").arg(index).arg(name), index);
    }
    _backdropCombo->clear();
    _backdropCombo->addItem("None", -1);
    for (const auto& [index, name] : _backdrops) {
        _backdropCombo->addItem(QString("%1  %2").arg(index).arg(name), index);
    }
    _settingPanel = false;
    _ready = true;
    const QString whose = _critterName.isEmpty() ? _script : _critterName;
    if (_readOnly) {
        setInfo(QString("%1's conversation, written by hand in scripts_src/foc/%2.ssl: for reading here, not for changing. "
                        "Everything that can be said is shown, also what the game shows only at times.")
                .arg(whose, _script));
        _saveButton->setEnabled(false);
        for (QWidget* w : std::initializer_list<QWidget*>{ _headCombo, _backdropCombo, _newReplyButton, _removeReplyButton, _moodCombo, _addOptionButton }) {
            w->setEnabled(false);
        }
    } else {
        setInfo(_new ? QString("A new conversation for %1: Save makes its script, %2.").arg(_critterName, _script)
                     : QString("%1's conversation (mod/dialog_src/%2.dlg).").arg(whose, _script));
    }
    refreshNodeList();
    restart();
    loadHead();
}

void DialogueEditorDialog::loadHead() {
    const QString headExpr = _headExpr;
    const QString bgExpr = _bgExpr;

    _runner->run({ "dialogue-head", "--head", headExpr, "--bg", bgExpr },
        [this, headExpr, bgExpr](const ModToolResult& result) {
            if (_headExpr != headExpr || _bgExpr != bgExpr) {
                return;
            }

            showHead(result);
        });
}

void DialogueEditorDialog::sizeHead() {
    if (_headName.isEmpty()) {
        return;
    }
    sound::stop();
    HeadFramingDialog dialog(_runner, _headName, _screenArt, _backdropArt, this);
    connect(&dialog, &HeadFramingDialog::headRendered, this, &DialogueEditorDialog::loadHead);
    dialog.exec();
}

void DialogueEditorDialog::showHead(const ModToolResult& result) {
    _strips.clear();
    _frames.clear();
    _queue.clear();
    _voices.clear();
    _gestures.clear();
    _modsOwnHead = false;
    _headName.clear();
    if (!result.ok) {
        setInfo(result.error, true);
        _screen->setHeadFrame(QImage());
        refreshPanel();
        return;
    }
    _headIndex = result.json.value("head_index").toInt(-1);
    const int bg = result.json.value("bg_index").toInt(-1);
    _settingPanel = true;
    _headCombo->setCurrentIndex(std::max(0, _headCombo->findData(_headIndex)));
    _backdropCombo->setCurrentIndex(std::max(0, _backdropCombo->findData(bg)));
    _settingPanel = false;
    const QJsonObject head = result.json.value("head").toObject();
    _headName = head.value("name").toString();
    const QJsonObject strips = head.value("strips").toObject();
    for (auto it = strips.constBegin(); it != strips.constEnd(); ++it) {
        _strips.insert(it.key(), QImage(it.value().toObject().value("png").toString()));
        _frames.insert(it.key(), it.value().toObject().value("frames").toInt());
    }
    for (const auto& v : head.value("voices").toArray()) {
        _voices << v.toString();
    }
    _modsOwnHead = head.value("mods_own").toBool();
    const QJsonObject gestures = head.value("gestures").toObject();
    for (auto it = gestures.constBegin(); it != gestures.constEnd(); ++it) {
        _gestures.insert(it.key(), HeadGestures::read(it.value().toObject()));
    }
    const QString bgPng = result.json.value("backdrop").toString();
    _backdropArt = bgPng.isEmpty() ? QImage() : QImage(bgPng);
    _screen->setBackdrop(_backdropArt);
    showIdle();
    refreshPanel();
}

// ---------------------------------------------------------------- the conversation

QString DialogueEditorDialog::mood() const {
    return _mood == 'g' ? "good" : (_mood == 'b' ? "bad" : "neutral");
}

QStringList DialogueEditorDialog::nodeNames() const {
    QStringList out;
    for (const Node& n : _nodes) {
        out << n.name;
    }
    return out;
}

const DialogueEditorDialog::Node* DialogueEditorDialog::node(const QString& name) const {
    const auto it = std::find_if(_nodes.begin(), _nodes.end(), [&](const Node& n) { return n.name == name; });
    return it == _nodes.end() ? nullptr : &*it;
}

DialogueEditorDialog::Node* DialogueEditorDialog::currentNodePtr() {
    const auto it = std::find_if(_nodes.begin(), _nodes.end(), [&](const Node& n) { return n.name == _current; });
    return it == _nodes.end() ? nullptr : &*it;
}

QList<int> DialogueEditorDialog::shownOptions() const {
    QList<int> out;
    const Node* n = node(_current);
    if (n) {
        for (int i = 0; i < n->options.size(); ++i) {
            if (n->options[i].low == _low) {
                out << i;
            }
        }
    }
    return out;
}

void DialogueEditorDialog::restart() {
    _mood = 'n';
    _queue.clear();
    _speaking = 0.0;
    sound::stop();
    goTo(node("start") ? QString("start") : (_nodes.isEmpty() ? QString() : _nodes.first().name));
}

void DialogueEditorDialog::goTo(const QString& name) {
    QString at = name;
    // a reply that moves on by itself (a goto with no condition) shows where it goes, as in the game
    for (int guard = 0; guard < 20; ++guard) {
        const Node* n = node(at);
        if (!n || n->hasSay) {
            break;
        }
        const auto it = std::find_if(n->routes.begin(), n->routes.end(), [](const QJsonValue& r) {
            return r.toArray().at(0).isNull();
        });
        if (it == n->routes.end()) {
            break;
        }
        at = it->toArray().at(1).toString();
    }
    showNode(at);
}

void DialogueEditorDialog::showNode(const QString& name) {
    _current = name;
    const Node* n = node(name);
    _speaking = 0.0;
    sound::stop();
    if (n && !n->mood.isEmpty()) {
        react(n->mood);
    }
    refreshScreen();
    refreshPanel();
    if (n && headSays(n->voice)) {
        playVoice();
    }
}

void DialogueEditorDialog::refreshScreen() {
    const Node* n = node(_current);
    if (!n) {
        _screen->setReply(QString());
        _screen->setOptions({});
        return;
    }
    _screen->setReply(n->hasSay ? n->say : QString());
    QList<DialogueScreenWidget::Option> shown;
    for (int i : shownOptions()) {
        shown << DialogueScreenWidget::Option{ n->options[i].text, n->options[i].mood, n->options[i].low };
    }
    _screen->setOptions(shown);
}

void DialogueEditorDialog::refreshNodeList() {
    _settingPanel = true;
    _nodeList->clear();
    for (const Node& n : _nodes) {
        _nodeList->addItem(QString("%1: %2").arg(n.name, n.hasSay ? firstWords(n.say) : QString("(goes on)")));
    }
    _settingPanel = false;
}

void DialogueEditorDialog::refreshPanel() {
    _settingPanel = true;
    const int row = static_cast<int>(nodeNames().indexOf(_current));
    _nodeList->setCurrentRow(row);
    if (row >= 0 && _nodeList->item(row)) {
        const Node& n = _nodes[row];
        _nodeList->item(row)->setText(QString("%1: %2").arg(n.name, n.hasSay ? firstWords(n.say) : QString("(goes on)")));
    }
    const Node* n = node(_current);
    _moodCombo->setCurrentIndex(std::max(0, _moodCombo->findData(n ? n->mood : QString())));
    _voiceCombo->clear();
    _voiceCombo->addItem("Not voiced", QString());
    for (const QString& v : _voices) {
        _voiceCombo->addItem(v, v);
    }
    if (n && !n->voice.isEmpty() && !_voices.contains(n->voice)) {
        _voiceCombo->addItem(headSays(n->voice) ? QString(n->voice).replace("+", ", then ") : n->voice + " (the head has no such line)",
            n->voice);
    }
    _voiceCombo->setCurrentIndex(std::max(0, _voiceCombo->findData(n ? n->voice : QString())));
    _voiceCombo->setEnabled(!_headName.isEmpty() && !_readOnly);
    _sizeHeadButton->setEnabled(!_headName.isEmpty()); // the head's own files, not the conversation
    _playButton->setEnabled(n && headSays(n->voice));
    _addVoiceButton->setEnabled(n && n->hasSay && _modsOwnHead && !_readOnly && !_addingVoice);
    _removeReplyButton->setEnabled(n && _current != "start" && !_readOnly);
    QStringList notes;
    if (n) {
        if (!n->routes.isEmpty()) {
            notes << QString("It moves on by itself when its code says (%1 route(s)): kept as it is.").arg(n->routes.size());
            for (const auto& r : n->routes) {
                const QString when = nullable(r.toArray().at(0));
                if (!when.isEmpty()) {
                    notes << QString("When %1: %2.").arg(when, r.toArray().at(1).toString());
                }
            }
        }
        if (n->code) {
            notes << "It runs code of its own as it is said: kept as it is.";
        }
        if (_screen->replyOverflows()) {
            notes << "Its words run past the box: the player scrolls them.";
        }
        const int shown = static_cast<int>(shownOptions().size());
        if (_screen->optionsShown() < shown) {
            notes << QString("Only %1 of its %2 options fit the box: the game gives the rest no button.")
                         .arg(_screen->optionsShown())
                         .arg(shown);
        }
        int conditional = 0;
        for (int i : shownOptions()) {
            conditional += n->options[i].cond.isEmpty() ? 0 : 1;
        }
        if (conditional) {
            notes << QString("%1 option(s) show only when their condition holds; all are shown here.").arg(conditional);
        }
    }
    _noteLabel->setText(notes.join(' '));
    _settingPanel = false;
}

void DialogueEditorDialog::chooseOption(int shown) {
    const QList<int> options = shownOptions();
    Node* n = currentNodePtr();
    if (!n || shown < 0 || shown >= options.size()) {
        return;
    }
    const Option o = n->options[options[shown]];
    if (!o.mood.isEmpty()) {
        react(o.mood);
    }
    if (o.target == "end") {
        setInfo("That option ends the talk. Start Again to begin again.");
    } else if (o.target == "fight") {
        setInfo("That option ends the talk, and they attack.");
    } else if (o.target == "barter") {
        setInfo("That option opens the trade screen; after it, this reply again.");
    } else if (node(o.target)) {
        setInfo(QString());
        goTo(o.target);
    } else {
        setInfo(QString("That option goes to %1, which is not a reply of this conversation.").arg(o.target), true);
    }
}

// ---------------------------------------------------------------- the head

void DialogueEditorDialog::react(const QString& mood) {
    // _talk_to_critter_reacts: one step toward good or bad, with its change of mood played
    if (mood == "good") {
        if (_mood == 'n') {
            queue("ng");
            _mood = 'g';
        } else if (_mood == 'b') {
            queue("bn");
            _mood = 'n';
        }
    } else if (mood == "bad") {
        if (_mood == 'n') {
            queue("nb");
            _mood = 'b';
        } else if (_mood == 'g') {
            queue("gn");
            _mood = 'n';
        }
    }
}

void DialogueEditorDialog::queue(const QString& file) {
    for (int f = 0; f < _frames.value(file); ++f) {
        _queue << QPair<QString, int>{ file, f };
    }
}

QImage DialogueEditorDialog::headFrame(const QString& file, int frame) const {
    const QImage strip = _strips.value(file);
    if (strip.isNull() || frame < 0 || frame >= _frames.value(file)) {
        return {};
    }
    return strip.copy(frame * HEAD_W, 0, HEAD_W, HEAD_H);
}

void DialogueEditorDialog::showIdle() {
    _screen->setHeadFrame(headFrame(QString(_mood) + "f1", 0));
}

void DialogueEditorDialog::tick() {
    if (_strips.isEmpty()) {
        return;
    }
    if (!_queue.isEmpty()) {
        const auto [file, frame] = _queue.takeFirst();
        _screen->setHeadFrame(headFrame(file, frame));
        _idleTicks = 0;
        return;
    }
    if (_speaking > 0.0) {
        const int ms = static_cast<int>(_clock.elapsed());
        if (ms > static_cast<int>(_speaking * 1000) + 150) {
            _speaking = 0.0;
            showIdle();
            return;
        }
        int frame = 0;
        for (const auto& [at, mouth] : _mouths) {
            if (at > ms) {
                break;
            }
            frame = mouth;
        }
        if (const HeadGestures gestures = _gestures.value(QString(_mood)); !gestures.isEmpty() && !_act.isEmpty()) {
            _screen->setHeadFrame(gestures.frame(HeadGestures::at(_act, ms), frame, HeadGestures::at(_lid, ms)));
            return;
        }
        _screen->setHeadFrame(headFrame(QString(_mood) + "p", frame));
        return;
    }
    // the fidgets: one of the mood's every 4 to 7 seconds, its first frame shown again when it ends
    if (++_idleTicks >= _nextFidget) {
        _idleTicks = 0;
        _nextFidget = 40 + static_cast<int>(QRandomGenerator::global()->bounded(30));
        QStringList fidgets;
        for (int k = 1; k <= 3; ++k) {
            const QString f = QString("%1f%2").arg(_mood).arg(k);
            if (_frames.value(f) > 0) {
                fidgets << f;
            }
        }
        if (!fidgets.isEmpty()) {
            queue(fidgets.at(static_cast<int>(QRandomGenerator::global()->bounded(fidgets.size()))));
            _queue << QPair<QString, int>{ QString(_mood) + "f1", 0 };
        }
    }
}

bool DialogueEditorDialog::headSays(const QString& voice) const {
    const QStringList lines = voice.split('+', Qt::SkipEmptyParts);
    return !lines.isEmpty() && std::all_of(lines.begin(), lines.end(), [this](const QString& line) { return _voices.contains(line); });
}

void DialogueEditorDialog::playVoice() {
    const Node* n = node(_current);
    if (!n || n->voice.isEmpty() || _headName.isEmpty()) {
        return;
    }
    const QString stem = n->voice;
    _runner->run({ "dialogue-voice", "--head", _headName, "--stem", stem }, [this, stem](const ModToolResult& result) {
        const Node* now = node(_current);
        if (!now || now->voice != stem) {
            return; // moved on meanwhile
        }
        if (!result.ok) {
            setInfo(result.error, true);
            return;
        }
        _mouths.clear();
        for (const auto& cue : result.json.value("mouths").toArray()) {
            _mouths << QPair<int, int>{ cue.toArray().at(0).toInt(), cue.toArray().at(1).toInt() };
        }
        _act = HeadGestures::readSteps(result.json.value("act"));
        _lid = HeadGestures::readSteps(result.json.value("lid"));
        _speaking = result.json.value("seconds").toDouble();
        sound::play(result.json.value("wav").toString());
        _clock.start();
    });
}

void DialogueEditorDialog::chooseVoice() {
    const QString sound = QtDialogs::openFile(this, "Choose a Recording of This Reply",
        "Recordings (*.wav *.mp3 *.ogg *.flac *.m4a);;All Files (*.*)");
    if (!sound.isEmpty()) {
        addVoice(sound);
    }
}

void DialogueEditorDialog::addVoice(const QString& sound) {
    const Node* n = node(_current);
    if (!n || !_modsOwnHead || _readOnly || _addingVoice) {
        return;
    }
    _addingVoice = true;
    setInfo("Making the recording the head's voiced line, with its lip-sync...");
    refreshPanel();
    _runner->run({ "dialogue-add-voice", "--head", _headName, "--sound", sound, "--words", n->say },
        [this, reply = _current, head = _headName](const ModToolResult& result) {
            _addingVoice = false;
            if (!result.ok) {
                setInfo("No voice.\n" + result.error, true);
                refreshPanel();
                return;
            }
            const QString stem = result.json.value("stem").toString();
            if (head == _headName && !_voices.contains(stem)) {
                _voices << stem;
            }
            for (Node& each : _nodes) {
                if (each.name == reply) {
                    each.voice = stem; // the reply it was recorded for, wherever the talk has gone since
                }
            }
            setInfo(QString("The reply is voiced: %1. Save keeps it, and Apply New Art puts it in the game.").arg(stem));
            refreshPanel();
            if (reply == _current && head == _headName) {
                playVoice();
            }
        });
}

void DialogueEditorDialog::setHead(int index) {
    _headExpr = index < 0 ? QString("-1") : QString::number(index);
    _mood = 'n';
    loadHead();
}

// ---------------------------------------------------------------- editing

void DialogueEditorDialog::setReplyText(const QString& text) {
    if (Node* n = currentNodePtr()) {
        n->say = text.simplified();
        n->hasSay = true;
        refreshScreen();
        refreshPanel();
    }
}

void DialogueEditorDialog::setReplyMood(const QString& mood) {
    if (Node* n = currentNodePtr()) {
        n->mood = mood;
        refreshPanel();
    }
}

void DialogueEditorDialog::setReplyVoice(const QString& voice) {
    if (Node* n = currentNodePtr()) {
        n->voice = voice;
        refreshPanel();
    }
}

void DialogueEditorDialog::addOption(const Option& option) {
    if (Node* n = currentNodePtr()) {
        n->options << option;
        refreshScreen();
        refreshPanel();
    }
}

void DialogueEditorDialog::setOption(int index, const Option& option) {
    Node* n = currentNodePtr();
    if (n && index >= 0 && index < n->options.size()) {
        n->options[index] = option;
        refreshScreen();
        refreshPanel();
    }
}

void DialogueEditorDialog::removeOption(int index) {
    Node* n = currentNodePtr();
    if (n && index >= 0 && index < n->options.size()) {
        n->options.removeAt(index);
        refreshScreen();
        refreshPanel();
    }
}

QString DialogueEditorDialog::uniqueNodeName() const {
    for (int k = 1;; ++k) {
        const QString name = QString("reply%1").arg(k);
        if (!node(name)) {
            return name;
        }
    }
}

QString DialogueEditorDialog::addReply(const QString& text) {
    Node n;
    n.name = uniqueNodeName();
    n.say = text.simplified();
    _nodes << n;
    refreshNodeList();
    return n.name;
}

void DialogueEditorDialog::setLowIntelligence(bool low) {
    _low = low;
    if (_lowCheck->isChecked() != low) {
        _lowCheck->setChecked(low);
    }
    refreshScreen();
    refreshPanel();
}

void DialogueEditorDialog::removeReply() {
    if (_current == "start" || !currentNodePtr()) {
        return;
    }
    const QString gone = _current;
    // a reply other replies' own code goes to (goto) stays: that code is kept as it is written
    for (const Node& n : _nodes) {
        for (const auto& r : n.routes) {
            if (r.toArray().at(1).toString() == gone) {
                setInfo(QString("Reply %1 is where %2's own code goes on to: it stays.").arg(gone, n.name), true);
                return;
            }
        }
    }
    int moved = 0;
    for (Node& n : _nodes) {
        for (Option& o : n.options) {
            if (o.target == gone) {
                o.target = "end";
                ++moved;
            }
        }
    }
    _nodes.erase(std::remove_if(_nodes.begin(), _nodes.end(), [&](const Node& n) { return n.name == gone; }), _nodes.end());
    refreshNodeList();
    goTo("start");
    setInfo(moved ? QString("Reply %1 removed: the %2 option(s) that led to it end the talk now.").arg(gone).arg(moved)
                  : QString("Reply %1 removed.").arg(gone));
}

void DialogueEditorDialog::editReply() {
    Node* n = currentNodePtr();
    if (!n || _readOnly) {
        return;
    }
    bool ok = false;
    const QString text = QInputDialog::getMultiLineText(this, "The Reply", "What the NPC says:", n->say, &ok);
    if (ok) {
        setReplyText(text);
    }
}

void DialogueEditorDialog::optionMenu(int shown, const QPoint& global) {
    const QList<int> options = shownOptions();
    Node* n = currentNodePtr();
    if (!n || shown < 0 || shown >= options.size()) {
        return;
    }
    const int index = options[shown];
    QMenu menu(this);
    if (_readOnly) {
        const Option& o = n->options[index];
        menu.addAction(o.cond.isEmpty() ? QString("Always shown") : QString("Shown when %1").arg(o.cond))->setEnabled(false);
        menu.addAction(o.target == "end" ? QString("Ends the talk") : QString("Goes to %1").arg(o.target))->setEnabled(false);
        menu.exec(global);
        return;
    }
    connect(menu.addAction("&Change Option..."), &QAction::triggered, this, [this, index]() { editOption(index); });
    QMenu* moods = menu.addMenu("&Mood");
    for (const auto& [label, value] : { QPair<QString, QString>{ "&Neutral", QString() }, { "&Good", "good" }, { "&Bad", "bad" } }) {
        QAction* a = moods->addAction(label);
        a->setCheckable(true);
        a->setChecked(n->options[index].mood == value);
        connect(a, &QAction::triggered, this, [this, index, v = value]() {
            if (Node* now = currentNodePtr()) {
                Option o = now->options[index];
                o.mood = v;
                setOption(index, o);
            }
        });
    }
    connect(menu.addAction("Move &Up"), &QAction::triggered, this, [this, index]() {
        if (Node* now = currentNodePtr(); now && index > 0) {
            now->options.swapItemsAt(index, index - 1);
            refreshScreen();
        }
    });
    connect(menu.addAction("Move &Down"), &QAction::triggered, this, [this, index]() {
        if (Node* now = currentNodePtr(); now && index + 1 < now->options.size()) {
            now->options.swapItemsAt(index, index + 1);
            refreshScreen();
        }
    });
    menu.addSeparator();
    connect(menu.addAction("&Remove Option"), &QAction::triggered, this, [this, index]() { removeOption(index); });
    menu.exec(global);
}

void DialogueEditorDialog::editOption(int index) {
    Node* n = currentNodePtr();
    if (!n) {
        return;
    }
    Option o = index >= 0 && index < n->options.size() ? n->options[index] : Option{ QString(), "end", QString(), QString(), QString(), _low };
    QDialog dialog(this);
    dialog.setWindowTitle(index >= 0 ? "Change Option" : "Add Option");
    auto* form = new QFormLayout(&dialog);
    auto* words = new QLineEdit(o.text);
    words->setObjectName("optionWords");
    form->addRow("What the player says:", words);
    auto* target = new QComboBox();
    target->setObjectName("optionTarget");
    for (const Node& each : _nodes) {
        target->addItem(QString("%1: %2").arg(each.name, each.hasSay ? firstWords(each.say) : QString("(goes on)")), each.name);
    }
    target->addItem("End: the talk ends", "end");
    target->addItem("Fight: the talk ends, and they attack", "fight");
    target->addItem("Barter: the trade screen, then this reply again", "barter");
    target->addItem("A new reply...", "__new__");
    target->setCurrentIndex(std::max(0, target->findData(o.target)));
    form->addRow("Goes to:", target);
    auto* moodBox = new QComboBox();
    moodBox->setObjectName("optionMood");
    moodBox->addItem("Neutral", QString());
    moodBox->addItem("Good: the head's mood moves toward good", "good");
    moodBox->addItem("Bad: the head's mood moves toward bad", "bad");
    moodBox->setCurrentIndex(std::max(0, moodBox->findData(o.mood)));
    form->addRow("Mood:", moodBox);
    auto* low = new QCheckBox("For a player of low Intelligence (3 or less)");
    low->setChecked(o.low);
    form->addRow(QString(), low);
    auto* cond = new QLineEdit(o.cond);
    cond->setPlaceholderText("always");
    cond->setToolTip("Script code: the option shows only when it holds (scripts_src/foc/foc_dlg.h's shorthands: "
                     "skill(), stat(), has(), gv(), lv() ...)");
    form->addRow("Shown when:", cond);
    auto* act = new QLineEdit(o.act);
    act->setPlaceholderText("nothing");
    act->setToolTip("Script code run when the player picks it (give(), take(), xp(), set_global_var() ...)");
    form->addRow("When picked:", act);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted || words->text().trimmed().isEmpty()) {
        return;
    }
    o.text = words->text().simplified();
    o.target = target->currentData().toString();
    o.mood = moodBox->currentData().toString();
    o.low = low->isChecked();
    o.cond = cond->text().trimmed();
    o.act = act->text().trimmed();
    if (o.target == "__new__") {
        bool ok = false;
        const QString text = QInputDialog::getMultiLineText(this, "New Reply", "What the NPC says to it:", QString(), &ok);
        if (!ok || text.trimmed().isEmpty()) {
            return;
        }
        o.target = addReply(text);
    }
    if (index >= 0) {
        setOption(index, o);
    } else {
        addOption(o);
    }
}

// ---------------------------------------------------------------- saving

QJsonObject DialogueEditorDialog::model() const {
    QJsonArray nodes;
    for (const Node& n : _nodes) {
        QJsonArray options;
        for (const Option& o : n.options) {
            options.append(QJsonObject{ { "text", o.text }, { "target", o.target }, { "mood", orNull(o.mood) },
                { "cond", orNull(o.cond) }, { "act", o.act }, { "low", o.low } });
        }
        nodes.append(QJsonObject{ { "name", n.name }, { "say", n.hasSay ? QJsonValue(n.say) : QJsonValue(QJsonValue::Null) },
            { "mood", orNull(n.mood) }, { "voice", orNull(n.voice) }, { "options", options }, { "routes", n.routes },
            { "code", n.code } });
    }
    return QJsonObject{ { "file", _file }, { "script", _script },
        { "head", QJsonObject{ { "expr", _headExpr }, { "bg", _bgExpr } } }, { "nodes", nodes } };
}

void DialogueEditorDialog::save() {
    if (!_ready) {
        return;
    }
    for (const Node& n : _nodes) {
        if (n.hasSay && n.say.trimmed().isEmpty()) {
            setInfo(QString("Reply %1 has no words yet.").arg(n.name), true);
            return;
        }
    }
    const QString path = QDir::temp().filePath(QString("muck-dialogue-%1.json").arg(_script));
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(QJsonDocument(model()).toJson()) <= 0 || !file.commit()) {
        setInfo("The conversation could not be handed over to the tools (" + path + ").", true);
        return;
    }
    _saveButton->setEnabled(false);
    setInfo("Saving: the dialogue file, then its script made and compiled...");
    _runner->run({ "dialogue-save", "--model", path, "--name", _critterName }, [this](const ModToolResult& result) {
        _saveButton->setEnabled(true);
        if (!result.ok) {
            setInfo(result.error, true);
            return;
        }
        _savedIndex = result.json.value("index").toInt(-1);
        _new = false;
        _infoLabel->setStyleSheet(ui::theme::styles::statusSuccess());
        _infoLabel->setText(QString("Saved: mod/dialog_src/%1.dlg, and its script made and compiled. The critter has "
                                    "it on the map when this closes; Tools > Apply New Art puts it in the game.")
                .arg(_script));
    });
}

} // namespace geck
