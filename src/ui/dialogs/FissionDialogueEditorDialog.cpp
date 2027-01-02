#include "FissionDialogueEditorDialog.h"

#include "project/FissionDialogueProjectStore.h"
#include "project/FissionScriptProject.h"
#include "project/FissionGameContentProjectStore.h"
#include "ui/dialogs/DialogueScreenWidget.h"
#include "ui/dialogs/FissionDialoguePreviewAssets.h"
#include "resource/GameResources.h"
#include "ui/theme/ThemeManager.h"

#include <QApplication>
#include <QClipboard>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFile>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QSaveFile>
#include <QSpinBox>
#include <QStringList>
#include <QVBoxLayout>

#include <algorithm>
#include <filesystem>
#include <optional>
#include <system_error>
#include <utility>

namespace geck {
namespace {

QString qString(const std::string& value)
{
    return QString::fromUtf8(value.data(), static_cast<qsizetype>(value.size()));
}

std::string lowerAscii(std::string value)
{
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char ch) {
        return ch >= 'A' && ch <= 'Z' ? static_cast<char>(ch + ('a' - 'A')) : static_cast<char>(ch);
    });
    return value;
}

QString reactionText(project::FissionDialogueReaction reaction)
{
    switch (reaction) {
    case project::FissionDialogueReaction::Good: return QStringLiteral("Good");
    case project::FissionDialogueReaction::Bad: return QStringLiteral("Bad");
    case project::FissionDialogueReaction::Neutral: return QStringLiteral("Neutral");
    }
    return QStringLiteral("Neutral");
}

QString optionSummary(const project::FissionDialogueOption& option)
{
    QString target = qString(option.target);
    if (!option.targetIsProcedure && lowerAscii(option.target) == "end") {
        target = QStringLiteral("End dialogue");
    }
    const QString iq = option.intelligence == 0 ? QStringLiteral("All IQ")
        : option.intelligence < 0 ? QStringLiteral("Low IQ %1").arg(-option.intelligence)
                                  : QStringLiteral("IQ %1+").arg(option.intelligence);
    return QStringLiteral("%1  ->  %2   [%3, %4]")
        .arg(qString(option.text), target, iq, reactionText(option.reaction));
}

bool writeAtomic(const std::filesystem::path& path, const std::string& contents, QString* error)
{
    std::error_code ec;
    std::filesystem::create_directories(path.parent_path(), ec);
    if (ec) {
        *error = QObject::tr("Could not create %1: %2")
            .arg(QString::fromStdString(path.parent_path().string()), QString::fromStdString(ec.message()));
        return false;
    }
    QSaveFile file(QString::fromStdString(path.string()));
    if (!file.open(QIODevice::WriteOnly)) {
        *error = QObject::tr("Could not write %1: %2")
            .arg(QString::fromStdString(path.string()), file.errorString());
        return false;
    }
    const QByteArray bytes(contents.data(), static_cast<qsizetype>(contents.size()));
    if (file.write(bytes) != bytes.size() || !file.commit()) {
        *error = QObject::tr("Could not commit %1: %2")
            .arg(QString::fromStdString(path.string()), file.errorString());
        return false;
    }
    return true;
}

bool readFile(const std::filesystem::path& path, std::optional<std::string>& contents, QString* error)
{
    std::error_code ec;
    const auto status = std::filesystem::symlink_status(path, ec);
    if (ec == std::errc::no_such_file_or_directory || (!ec && status.type() == std::filesystem::file_type::not_found)) {
        contents.reset();
        return true;
    }
    if (ec || status.type() != std::filesystem::file_type::regular) {
        *error = QObject::tr("Generated dialogue destination is not a regular file: %1")
            .arg(QString::fromStdString(path.string()));
        return false;
    }
    QFile file(QString::fromStdString(path.string()));
    if (!file.open(QIODevice::ReadOnly)) {
        *error = QObject::tr("Could not inspect existing dialogue file %1: %2")
            .arg(QString::fromStdString(path.string()), file.errorString());
        return false;
    }
    const QByteArray bytes = file.readAll();
    if (file.error() != QFileDevice::NoError) {
        *error = QObject::tr("Could not read existing dialogue file %1: %2")
            .arg(QString::fromStdString(path.string()), file.errorString());
        return false;
    }
    contents = std::string(bytes.constData(), static_cast<std::size_t>(bytes.size()));
    return true;
}

class DialogueOptionDialog final : public QDialog {
public:
    DialogueOptionDialog(const project::FissionDialogueProject& dialogue,
        const project::FissionDialogueOption& option, QWidget* parent)
        : QDialog(parent)
    {
        setWindowTitle(QStringLiteral("Player Option"));
        setModal(true);
        auto* layout = new QVBoxLayout(this);
        auto* form = new QFormLayout();
        _text = new QLineEdit(qString(option.text));
        _text->setObjectName(QStringLiteral("fissionDialogueOptionText"));
        form->addRow(QObject::tr("Option text:"), _text);
        _target = new QComboBox();
        _target->setEditable(true);
        _target->setInsertPolicy(QComboBox::NoInsert);
        _target->addItem(QStringLiteral("end"));
        for (const auto& node : dialogue.nodes) _target->addItem(qString(node.id));
        _target->setCurrentText(qString(option.target));
        _target->setObjectName(QStringLiteral("fissionDialogueOptionTarget"));
        form->addRow(QObject::tr("Next reply or procedure:"), _target);
        _iq = new QSpinBox();
        _iq->setRange(-10, 10);
        _iq->setValue(option.intelligence);
        _iq->setObjectName(QStringLiteral("fissionDialogueOptionIntelligence"));
        form->addRow(QObject::tr("IQ (-10 to -1: low, 0: all, 1 to 10: normal):"), _iq);
        _reaction = new QComboBox();
        _reaction->addItem(QObject::tr("Neutral"), static_cast<int>(project::FissionDialogueReaction::Neutral));
        _reaction->addItem(QObject::tr("Good"), static_cast<int>(project::FissionDialogueReaction::Good));
        _reaction->addItem(QObject::tr("Bad"), static_cast<int>(project::FissionDialogueReaction::Bad));
        _reaction->setCurrentIndex(_reaction->findData(static_cast<int>(option.reaction)));
        _reaction->setObjectName(QStringLiteral("fissionDialogueOptionReaction"));
        form->addRow(QObject::tr("Head reaction:"), _reaction);
        layout->addLayout(form);
        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
        QObject::connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
        QObject::connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
        layout->addWidget(buttons);
    }

    project::FissionDialogueOption option() const
    {
        project::FissionDialogueOption result;
        result.text = _text->text().trimmed().toUtf8().toStdString();
        result.target = _target->currentText().trimmed().toUtf8().toStdString();
        result.targetIsProcedure = std::none_of(_dialogueNodes.begin(), _dialogueNodes.end(), [&](const QString& node) {
            return node.compare(_target->currentText().trimmed(), Qt::CaseInsensitive) == 0;
        }) && _target->currentText().trimmed().compare(QStringLiteral("end"), Qt::CaseInsensitive) != 0;
        result.intelligence = _iq->value();
        result.reaction = static_cast<project::FissionDialogueReaction>(_reaction->currentData().toInt());
        return result;
    }

    void setNodeNames(const project::FissionDialogueProject& dialogue)
    {
        for (const auto& node : dialogue.nodes) _dialogueNodes << qString(node.id);
    }

private:
    QLineEdit* _text = nullptr;
    QComboBox* _target = nullptr;
    QSpinBox* _iq = nullptr;
    QComboBox* _reaction = nullptr;
    QStringList _dialogueNodes;
};

} // namespace

FissionDialogueEditorDialog::FissionDialogueEditorDialog(
    const project::Project& project,
    std::string scriptName,
    int scriptProgramIndex,
    QString critterName,
    resource::GameResources* resources,
    QWidget* parent)
    : QDialog(parent)
    , _project(project)
    , _resources(resources)
    , _scriptName(std::move(scriptName))
    , _scriptProgramIndex(scriptProgramIndex)
    , _critterName(std::move(critterName))
{
    setWindowTitle(_critterName.isEmpty()
        ? tr("FISSION Dialogue Studio - %1").arg(qString(_scriptName))
        : tr("FISSION Dialogue Studio - %1").arg(_critterName));
    setModal(true);
    buildUi();

    const auto metadataPath = _project.workspace().editorDataPath() / "fission_dialogue" / (_scriptName + ".json");
    std::error_code ec;
    const auto metadataStatus = std::filesystem::symlink_status(metadataPath, ec);
    _metadataExisted = !ec && metadataStatus.type() == std::filesystem::file_type::regular;

    std::string error;
    const auto loaded = project::FissionDialogueProjectStore::load(_project, _scriptName, &error);
    if (!loaded) {
        setStatus(tr("Could not load dialogue data: %1").arg(QString::fromStdString(error)), true);
        return;
    }
    _dialogue = *loaded;
    if (_dialogue.nodes.empty()) {
        project::FissionDialogueNode start;
        start.id = "start";
        start.replyMessageId = 0;
        start.replyText.clear();
        _dialogue.nodes.push_back(std::move(start));
        _dialogue.startNode = "start";
    }

    std::string contentError;
    if (const auto content = project::FissionGameContentProjectStore::load(_project, &contentError)) {
        const auto head = std::find_if(content->heads.begin(), content->heads.end(), [this](const auto& entry) {
            return entry.npcScript == _scriptName;
        });
        if (head != content->heads.end()) {
            _headInfo->setText(tr("Registered talking head: %1\nGood / neutral / bad fidget counts: %2 / %3 / %4")
                .arg(QString::fromStdString(head->assetName))
                .arg(head->goodFidgetCount)
                .arg(head->neutralFidgetCount)
                .arg(head->badFidgetCount));
            loadPreviewAssets(&*head);
        } else {
            _headInfo->setText(tr("No talking head is registered for this script yet. You can author dialogue now and assign a head later in Project > NPC Heads and Backgrounds."));
            loadPreviewAssets(nullptr);
        }
    } else {
        _headInfo->setText(tr("NPC presentation settings could not be read: %1").arg(QString::fromStdString(contentError)));
        loadPreviewAssets(nullptr);
    }

    _ready = true;
    refreshNodes();
    if (!_dialogue.nodes.empty()) {
        _nodeList->setCurrentRow(0);
        loadCurrentNode();
    }
    const auto sourceRelative = project::fissionScriptSourceRelativePath(_scriptName);
    const auto sourcePath = sourceRelative ? _project.workspace().resolveContentPath(*sourceRelative) : std::nullopt;
    std::error_code sourceError;
    bool hasProjectSource = false;
    if (sourcePath && _project.workspace().isSafeContentPath(*sourcePath)) {
        const auto sourceStatus = std::filesystem::symlink_status(*sourcePath, sourceError);
        hasProjectSource = !sourceError && sourceStatus.type() == std::filesystem::file_type::regular;
    }
    if (hasProjectSource) {
        setStatus(tr("Project dialogue is stored separately from your SSL source. Save generates the native message file and a managed SSL include."));
    } else {
        setStatus(tr("No editable SSL source is present in this project. You can still preview dialogue and generate its native .msg file; the compiled .int and talk_p_proc remain unchanged."));
    }
}

void FissionDialogueEditorDialog::loadPreviewAssets(const project::FissionHeadDefinition* head)
{
    if (head != nullptr) {
        _previewHead = *head;
    } else {
        _previewHead.reset();
    }
    if (_previewReaction != nullptr) {
        _previewReaction->setEnabled(_previewHead.has_value() && _resources != nullptr);
    }
    refreshPreviewAssets();
}

void FissionDialogueEditorDialog::refreshPreviewAssets()
{
    if (_resources == nullptr) {
        _screen->setFallbackPreview();
        _previewHint->setText(tr("No active project resource context was supplied. Previewing the fallback layout."));
        return;
    }

    auto reaction = FissionDialoguePreviewReaction::Neutral;
    if (_previewReaction != nullptr) {
        switch (_previewReaction->currentData().toInt()) {
        case static_cast<int>(FissionDialoguePreviewReaction::Good):
            reaction = FissionDialoguePreviewReaction::Good;
            break;
        case static_cast<int>(FissionDialoguePreviewReaction::Bad):
            reaction = FissionDialoguePreviewReaction::Bad;
            break;
        default:
            break;
        }
    }
    const auto assets = loadFissionDialoguePreviewAssets(
        *_resources, _previewHead ? &*_previewHead : nullptr, reaction);
    if (assets.screenLoaded) {
        _screen->setArt(assets.screen, assets.font, assets.colors);
    } else {
        _screen->setFallbackPreview();
        if (assets.fontLoaded) {
            _screen->setArt(QImage(), assets.font, assets.colors);
        }
    }
    _screen->setBackdrop(assets.backdrop);
    _screen->setHeadFrame(assets.head);
    _previewHint->setText(assets.description);
}

void FissionDialogueEditorDialog::buildUi()
{
    auto* main = new QHBoxLayout(this);
    main->setContentsMargins(12, 12, 12, 12);
    main->setSpacing(14);

    auto* left = new QVBoxLayout();
    auto* previewHeader = new QHBoxLayout();
    auto* title = new QLabel(tr("GAME PREVIEW"));
    title->setStyleSheet(QStringLiteral("font-weight: 700; letter-spacing: 1px;"));
    previewHeader->addWidget(title);
    previewHeader->addStretch(1);
    _previewReaction = new QComboBox();
    _previewReaction->setObjectName(QStringLiteral("fissionDialoguePreviewReaction"));
    _previewReaction->addItem(tr("Neutral"), static_cast<int>(FissionDialoguePreviewReaction::Neutral));
    _previewReaction->addItem(tr("Good"), static_cast<int>(FissionDialoguePreviewReaction::Good));
    _previewReaction->addItem(tr("Bad"), static_cast<int>(FissionDialoguePreviewReaction::Bad));
    _previewReaction->setEnabled(false);
    previewHeader->addWidget(_previewReaction);
    left->addLayout(previewHeader);
    _screen = new DialogueScreenWidget();
    _screen->setObjectName(QStringLiteral("fissionDialogueScreen"));
    _screen->setFallbackPreview();
    left->addWidget(_screen, 1);
    _previewHint = new QLabel(tr("Waiting for the active project's Fallout dialogue assets."));
    _previewHint->setWordWrap(true);
    _previewHint->setStyleSheet(ui::theme::styles::mutedText());
    left->addWidget(_previewHint);
    main->addLayout(left, 1);

    auto* right = new QVBoxLayout();
    right->setSpacing(8);
    auto* header = new QLabel(tr("CONVERSATION GRAPH"));
    header->setStyleSheet(QStringLiteral("font-weight: 700; letter-spacing: 1px;"));
    right->addWidget(header);
    _headInfo = new QLabel();
    _headInfo->setWordWrap(true);
    _headInfo->setStyleSheet(ui::theme::styles::mutedText());
    right->addWidget(_headInfo);

    auto* nodesBox = new QGroupBox(tr("Replies"));
    auto* nodesLayout = new QVBoxLayout(nodesBox);
    _nodeList = new QListWidget();
    _nodeList->setObjectName(QStringLiteral("fissionDialogueNodeList"));
    nodesLayout->addWidget(_nodeList, 1);
    auto* nodeButtons = new QHBoxLayout();
    auto* newNode = new QPushButton(tr("Add Reply"));
    newNode->setObjectName(QStringLiteral("addFissionDialogueNodeButton"));
    _removeNodeButton = new QPushButton(tr("Remove"));
    _removeNodeButton->setObjectName(QStringLiteral("removeFissionDialogueNodeButton"));
    _makeStartButton = new QPushButton(tr("Make Start"));
    _makeStartButton->setObjectName(QStringLiteral("makeFissionDialogueStartButton"));
    nodeButtons->addWidget(newNode);
    nodeButtons->addWidget(_removeNodeButton);
    nodeButtons->addWidget(_makeStartButton);
    nodesLayout->addLayout(nodeButtons);
    right->addWidget(nodesBox, 1);

    auto* replyBox = new QGroupBox(tr("Selected Reply"));
    auto* replyForm = new QFormLayout(replyBox);
    _replyEdit = new QLineEdit();
    _replyEdit->setObjectName(QStringLiteral("fissionDialogueReplyText"));
    replyForm->addRow(tr("NPC says:"), _replyEdit);
    _voiceEdit = new QLineEdit();
    _voiceEdit->setObjectName(QStringLiteral("fissionDialogueReplyVoice"));
    _voiceEdit->setPlaceholderText(tr("Optional speech asset name"));
    replyForm->addRow(tr("Voice asset:"), _voiceEdit);
    right->addWidget(replyBox);

    auto* optionsBox = new QGroupBox(tr("Player Options"));
    auto* optionsLayout = new QVBoxLayout(optionsBox);
    _optionList = new QListWidget();
    _optionList->setObjectName(QStringLiteral("fissionDialogueOptionList"));
    optionsLayout->addWidget(_optionList, 1);
    auto* optionButtons = new QHBoxLayout();
    auto* add = new QPushButton(tr("Add Option"));
    add->setObjectName(QStringLiteral("addFissionDialogueOptionButton"));
    auto* edit = new QPushButton(tr("Edit"));
    edit->setObjectName(QStringLiteral("editFissionDialogueOptionButton"));
    _removeOptionButton = new QPushButton(tr("Remove"));
    _removeOptionButton->setObjectName(QStringLiteral("removeFissionDialogueOptionButton"));
    optionButtons->addWidget(add);
    optionButtons->addWidget(edit);
    optionButtons->addWidget(_removeOptionButton);
    optionsLayout->addLayout(optionButtons);
    right->addWidget(optionsBox, 1);

    _status = new QLabel();
    _status->setObjectName(QStringLiteral("fissionDialogueStatus"));
    _status->setWordWrap(true);
    right->addWidget(_status);

    auto* footer = new QHBoxLayout();
    auto* copy = new QPushButton(tr("Copy SSL Integration Snippet"));
    copy->setObjectName(QStringLiteral("copyFissionDialogueIntegrationButton"));
    auto* saveButton = new QPushButton(tr("Save Dialogue"));
    saveButton->setObjectName(QStringLiteral("saveFissionDialogueButton"));
    auto* close = new QPushButton(tr("Close"));
    footer->addWidget(copy);
    footer->addStretch(1);
    footer->addWidget(saveButton);
    footer->addWidget(close);
    right->addLayout(footer);
    main->addLayout(right, 1);

    connect(_nodeList, &QListWidget::currentRowChanged, this, &FissionDialogueEditorDialog::selectNode);
    connect(newNode, &QPushButton::clicked, this, &FissionDialogueEditorDialog::addNode);
    connect(_removeNodeButton, &QPushButton::clicked, this, &FissionDialogueEditorDialog::removeNode);
    connect(_makeStartButton, &QPushButton::clicked, this, &FissionDialogueEditorDialog::makeStartNode);
    connect(add, &QPushButton::clicked, this, &FissionDialogueEditorDialog::addOption);
    connect(edit, &QPushButton::clicked, this, &FissionDialogueEditorDialog::editOption);
    connect(_removeOptionButton, &QPushButton::clicked, this, &FissionDialogueEditorDialog::removeOption);
    connect(_optionList, &QListWidget::itemDoubleClicked, this, &FissionDialogueEditorDialog::editOption);
    connect(_screen, &DialogueScreenWidget::optionClicked, this, &FissionDialogueEditorDialog::followPreviewOption);
    connect(_previewReaction, &QComboBox::currentIndexChanged, this, [this] { refreshPreviewAssets(); });
    connect(_replyEdit, &QLineEdit::textEdited, this, [this] { if (!_loadingUi) refreshPreview(); });
    connect(_voiceEdit, &QLineEdit::textEdited, this, [this] { if (!_loadingUi) storeCurrentNode(); });
    connect(saveButton, &QPushButton::clicked, this, &FissionDialogueEditorDialog::save);
    connect(copy, &QPushButton::clicked, this, &FissionDialogueEditorDialog::copyIntegrationSnippet);
    connect(close, &QPushButton::clicked, this, &QDialog::reject);
    resize(1180, 760);
}

int FissionDialogueEditorDialog::currentNodeIndex() const
{
    return _nodeList != nullptr ? _nodeList->currentRow() : -1;
}

int FissionDialogueEditorDialog::nextMessageId() const
{
    int next = 0;
    for (const auto& node : _dialogue.nodes) {
        next = std::max(next, node.replyMessageId + 1);
        for (const auto& option : node.options) next = std::max(next, option.messageId + 1);
    }
    return next;
}

void FissionDialogueEditorDialog::refreshNodes()
{
    const int selected = currentNodeIndex();
    _loadingUi = true;
    _nodeList->clear();
    for (const auto& node : _dialogue.nodes) {
        const bool start = lowerAscii(node.id) == lowerAscii(_dialogue.startNode);
        auto* item = new QListWidgetItem(start
            ? tr("★  %1  (Start)").arg(qString(node.id))
            : qString(node.id));
        item->setData(Qt::UserRole, qString(node.id));
        _nodeList->addItem(item);
    }
    if (!_dialogue.nodes.empty()) _nodeList->setCurrentRow(std::clamp(selected, 0, static_cast<int>(_dialogue.nodes.size()) - 1));
    _loadingUi = false;
    _removeNodeButton->setEnabled(_dialogue.nodes.size() > 1 && selected >= 0);
    _makeStartButton->setEnabled(selected >= 0
        && lowerAscii(_dialogue.nodes[static_cast<std::size_t>(std::max(0, selected))].id) != lowerAscii(_dialogue.startNode));
}

void FissionDialogueEditorDialog::selectNode(int row)
{
    if (_loadingUi) return;
    if (row >= 0 && row < static_cast<int>(_dialogue.nodes.size())) loadCurrentNode();
}

void FissionDialogueEditorDialog::loadCurrentNode()
{
    const int index = currentNodeIndex();
    if (index < 0 || index >= static_cast<int>(_dialogue.nodes.size())) return;
    _loadingUi = true;
    const auto& node = _dialogue.nodes[static_cast<std::size_t>(index)];
    _replyEdit->setText(qString(node.replyText));
    _voiceEdit->setText(qString(node.replyAudio));
    _loadingUi = false;
    refreshOptions();
    refreshPreview();
    _removeNodeButton->setEnabled(_dialogue.nodes.size() > 1);
    _makeStartButton->setEnabled(lowerAscii(node.id) != lowerAscii(_dialogue.startNode));
}

void FissionDialogueEditorDialog::storeCurrentNode()
{
    const int index = currentNodeIndex();
    if (index < 0 || index >= static_cast<int>(_dialogue.nodes.size())) return;
    auto& node = _dialogue.nodes[static_cast<std::size_t>(index)];
    node.replyText = _replyEdit->text().toUtf8().toStdString();
    node.replyAudio = _voiceEdit->text().trimmed().toUtf8().toStdString();
}

void FissionDialogueEditorDialog::refreshOptions()
{
    _optionList->clear();
    const int index = currentNodeIndex();
    if (index < 0 || index >= static_cast<int>(_dialogue.nodes.size())) return;
    for (const auto& option : _dialogue.nodes[static_cast<std::size_t>(index)].options) {
        _optionList->addItem(optionSummary(option));
    }
    _removeOptionButton->setEnabled(_optionList->count() > 0);
}

void FissionDialogueEditorDialog::refreshPreview()
{
    const int index = currentNodeIndex();
    if (index < 0 || index >= static_cast<int>(_dialogue.nodes.size())) {
        _screen->setReply(QString());
        _screen->setOptions({});
        return;
    }
    storeCurrentNode();
    const auto& node = _dialogue.nodes[static_cast<std::size_t>(index)];
    _screen->setReply(qString(node.replyText));
    QList<DialogueScreenWidget::Option> options;
    for (const auto& option : node.options) {
        QString mood;
        if (option.reaction == project::FissionDialogueReaction::Good) mood = QStringLiteral("good");
        else if (option.reaction == project::FissionDialogueReaction::Bad) mood = QStringLiteral("bad");
        options.push_back({ qString(option.text), mood, option.intelligence < 0 });
    }
    _screen->setOptions(options);
}

void FissionDialogueEditorDialog::addNode()
{
    storeCurrentNode();
    int suffix = 1;
    QString id;
    do { id = QStringLiteral("reply%1").arg(suffix++); }
    while (std::any_of(_dialogue.nodes.begin(), _dialogue.nodes.end(), [&](const auto& node) {
        return qString(node.id).compare(id, Qt::CaseInsensitive) == 0;
    }));
    project::FissionDialogueNode node;
    node.id = id.toStdString();
    node.replyMessageId = nextMessageId();
    node.replyText = "";
    _dialogue.nodes.push_back(std::move(node));
    refreshNodes();
    _nodeList->setCurrentRow(static_cast<int>(_dialogue.nodes.size()) - 1);
    loadCurrentNode();
}

void FissionDialogueEditorDialog::removeNode()
{
    const int index = currentNodeIndex();
    if (index < 0 || index >= static_cast<int>(_dialogue.nodes.size()) || _dialogue.nodes.size() <= 1) return;
    const std::string id = _dialogue.nodes[static_cast<std::size_t>(index)].id;
    if (lowerAscii(id) == lowerAscii(_dialogue.startNode)) {
        setStatus(tr("Choose another start reply before removing this one."), true);
        return;
    }
    for (const auto& node : _dialogue.nodes) {
        for (const auto& option : node.options) {
            if (!option.targetIsProcedure && lowerAscii(option.target) == lowerAscii(id)) {
                setStatus(tr("Another option still points to '%1'. Change that link before removing this reply.")
                    .arg(qString(id)), true);
                return;
            }
        }
    }
    _dialogue.nodes.erase(_dialogue.nodes.begin() + index);
    refreshNodes();
    loadCurrentNode();
}

void FissionDialogueEditorDialog::makeStartNode()
{
    const int index = currentNodeIndex();
    if (index < 0 || index >= static_cast<int>(_dialogue.nodes.size())) return;
    _dialogue.startNode = _dialogue.nodes[static_cast<std::size_t>(index)].id;
    refreshNodes();
    _nodeList->setCurrentRow(index);
    setStatus(tr("The start reply is now '%1'.").arg(qString(_dialogue.startNode)));
}

void FissionDialogueEditorDialog::addOption()
{
    storeCurrentNode();
    const int index = currentNodeIndex();
    if (index < 0 || index >= static_cast<int>(_dialogue.nodes.size())) return;
    auto& node = _dialogue.nodes[static_cast<std::size_t>(index)];
    if (node.options.size() >= project::kFissionDialogueMaximumOptionsPerNode) {
        setStatus(tr("FISSION allows no more than 30 options for one reply."), true);
        return;
    }
    project::FissionDialogueOption option;
    option.messageId = nextMessageId();
    option.text = "Continue";
    option.target = "end";
    DialogueOptionDialog dialog(_dialogue, option, this);
    dialog.setNodeNames(_dialogue);
    if (dialog.exec() != QDialog::Accepted) return;
    auto edited = dialog.option();
    edited.messageId = option.messageId;
    node.options.push_back(std::move(edited));
    refreshOptions();
    refreshPreview();
    _optionList->setCurrentRow(_optionList->count() - 1);
}

void FissionDialogueEditorDialog::editOption()
{
    storeCurrentNode();
    const int nodeIndex = currentNodeIndex();
    const int optionIndex = _optionList->currentRow();
    if (nodeIndex < 0 || nodeIndex >= static_cast<int>(_dialogue.nodes.size())
        || optionIndex < 0 || optionIndex >= static_cast<int>(_dialogue.nodes[static_cast<std::size_t>(nodeIndex)].options.size())) return;
    auto& option = _dialogue.nodes[static_cast<std::size_t>(nodeIndex)].options[static_cast<std::size_t>(optionIndex)];
    DialogueOptionDialog dialog(_dialogue, option, this);
    dialog.setNodeNames(_dialogue);
    if (dialog.exec() != QDialog::Accepted) return;
    const int messageId = option.messageId;
    option = dialog.option();
    option.messageId = messageId;
    refreshOptions();
    refreshPreview();
    _optionList->setCurrentRow(optionIndex);
}

void FissionDialogueEditorDialog::removeOption()
{
    const int nodeIndex = currentNodeIndex();
    const int optionIndex = _optionList->currentRow();
    if (nodeIndex < 0 || nodeIndex >= static_cast<int>(_dialogue.nodes.size()) || optionIndex < 0) return;
    auto& options = _dialogue.nodes[static_cast<std::size_t>(nodeIndex)].options;
    if (optionIndex >= static_cast<int>(options.size())) return;
    options.erase(options.begin() + optionIndex);
    refreshOptions();
    refreshPreview();
}

void FissionDialogueEditorDialog::followPreviewOption(int index)
{
    const int nodeIndex = currentNodeIndex();
    if (nodeIndex < 0 || nodeIndex >= static_cast<int>(_dialogue.nodes.size())) return;
    const auto& options = _dialogue.nodes[static_cast<std::size_t>(nodeIndex)].options;
    if (index < 0 || index >= static_cast<int>(options.size())) return;
    const auto& option = options[static_cast<std::size_t>(index)];
    if (option.targetIsProcedure || lowerAscii(option.target) == "end") {
        setStatus(tr("This option leaves the visual graph and enters %1.").arg(qString(option.target)));
        return;
    }
    const auto target = std::find_if(_dialogue.nodes.begin(), _dialogue.nodes.end(), [&](const auto& node) {
        return lowerAscii(node.id) == lowerAscii(option.target);
    });
    if (target == _dialogue.nodes.end()) return;
    _nodeList->setCurrentRow(static_cast<int>(std::distance(_dialogue.nodes.begin(), target)));
}

QString FissionDialogueEditorDialog::integrationSnippet() const
{
    const QString include = QString::fromStdString(project::fissionDialogueIncludeDirective(_scriptName));
    const QString call = QStringLiteral("call %1;").arg(QString::fromStdString(
        project::fissionDialogueTalkProcedureName(_scriptName)));
    return include + QStringLiteral("\n\n// Add this call inside your existing talk_p_proc:\n") + call + QStringLiteral("\n");
}

void FissionDialogueEditorDialog::copyIntegrationSnippet()
{
    QApplication::clipboard()->setText(integrationSnippet());
    setStatus(tr("Copied the include directive and talk_p_proc call. Add the call inside your existing talk_p_proc; do not create a duplicate procedure."));
}

void FissionDialogueEditorDialog::setStatus(const QString& text, bool error)
{
    _status->setText(text);
    _status->setStyleSheet(error ? ui::theme::styles::statusError() : ui::theme::styles::statusInfo());
}

void FissionDialogueEditorDialog::save()
{
    if (!_ready) return;
    storeCurrentNode();
    std::string error;
    const auto generated = project::serializeFissionDialogueProject(_dialogue, _scriptProgramIndex, &error);
    if (!generated) {
        const auto issues = project::validateFissionDialogueProject(_dialogue);
        QString message = QString::fromStdString(error);
        if (!issues.empty()) {
            message += QStringLiteral("\n\n") + QString::fromStdString(issues.front().field + ": " + issues.front().message);
        }
        setStatus(message, true);
        return;
    }

    struct PendingWrite {
        std::filesystem::path path;
        std::string contents;
        std::optional<std::string> previous;
    };
    std::vector<PendingWrite> writes;
    for (const auto& file : generated->files) {
        const auto path = _project.workspace().resolveContentPath(file.relativePath);
        if (!path || !_project.workspace().isSafeContentPath(*path)) {
            setStatus(tr("Generated dialogue path is not safely contained in the project: %1")
                .arg(QString::fromStdString(file.relativePath)), true);
            return;
        }
        PendingWrite pending;
        pending.path = *path;
        pending.contents = file.contents;
        QString readError;
        if (!readFile(pending.path, pending.previous, &readError)) {
            setStatus(readError, true);
            return;
        }
        if (pending.previous && !_metadataExisted) {
            setStatus(tr("Refusing to replace an existing file not yet owned by MUCK dialogue metadata: %1")
                .arg(QString::fromStdString(pending.path.string())), true);
            return;
        }
        writes.push_back(std::move(pending));
    }

    std::size_t committed = 0;
    QString writeError;
    for (; committed < writes.size(); ++committed) {
        if (!writeAtomic(writes[committed].path, writes[committed].contents, &writeError)) break;
    }
    if (committed != writes.size()) {
        for (std::size_t index = 0; index < committed; ++index) {
            if (writes[index].previous) {
                QString ignored;
                (void)writeAtomic(writes[index].path, *writes[index].previous, &ignored);
            } else {
                std::error_code ec;
                std::filesystem::remove(writes[index].path, ec);
            }
        }
        setStatus(writeError, true);
        return;
    }

    if (!project::FissionDialogueProjectStore::save(_project, _dialogue, &error)) {
        for (const auto& write : writes) {
            if (write.previous) {
                QString ignored;
                (void)writeAtomic(write.path, *write.previous, &ignored);
            } else {
                std::error_code ec;
                std::filesystem::remove(write.path, ec);
            }
        }
        setStatus(tr("Runtime files were rolled back because dialogue metadata could not be saved: %1")
            .arg(QString::fromStdString(error)), true);
        return;
    }
    _metadataExisted = true;
    setStatus(tr("Saved project dialogue. Generated text/english/dialog/%1.msg and scripts/%1_dialogue.ssl. Your main .ssl was not changed. Copy the integration snippet and add the call to your existing talk_p_proc.")
        .arg(qString(_scriptName)));
}

} // namespace geck
