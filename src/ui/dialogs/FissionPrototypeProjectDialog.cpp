#include "FissionPrototypeProjectDialog.h"

#include "fission/FissionIds.h"
#include "fission/FissionAiRegistry.h"
#include "fission/FissionProtoLoader.h"
#include "format/pro/Pro.h"
#include "format/map/MapScript.h"
#include "project/FissionProtoProjectStore.h"
#include "reader/pro/ProReader.h"
#include "resource/GameResources.h"
#include "ui/QtDialogs.h"
#include "ui/dialogs/FissionAiPacketProjectDialog.h"
#include "ui/dialogs/ProEditorDialog.h"
#include "ui/dialogs/ScriptSelectorDialog.h"
#include "writer/pro/ProWriter.h"

#include <QAbstractItemView>
#include <QByteArray>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QRegularExpression>
#include <QRegularExpressionValidator>
#include <QTreeWidget>
#include <QStringList>
#include <QTextEdit>
#include <QVBoxLayout>

#include <algorithm>
#include <exception>
#include <limits>
#include <optional>
#include <filesystem>
#include <memory>
#include <string>
#include <system_error>
#include <utility>

namespace geck {
namespace {

using project::FissionProtoDefinition;
using project::FissionProtoProject;
using project::FissionProtoType;
namespace fs = std::filesystem;

const char* protoTypeLabel(FissionProtoType type)
{
    switch (type) {
        case FissionProtoType::Item: return "Item";
        case FissionProtoType::Critter: return "Critter";
        case FissionProtoType::Scenery: return "Scenery";
        case FissionProtoType::Wall: return "Wall";
        case FissionProtoType::Tile: return "Tile";
        case FissionProtoType::Misc: return "Miscellaneous";
    }
    return "Unknown";
}

Pro::OBJECT_TYPE toObjectType(FissionProtoType type)
{
    switch (type) {
        case FissionProtoType::Item: return Pro::OBJECT_TYPE::ITEM;
        case FissionProtoType::Critter: return Pro::OBJECT_TYPE::CRITTER;
        case FissionProtoType::Scenery: return Pro::OBJECT_TYPE::SCENERY;
        case FissionProtoType::Wall: return Pro::OBJECT_TYPE::WALL;
        case FissionProtoType::Tile: return Pro::OBJECT_TYPE::TILE;
        case FissionProtoType::Misc: return Pro::OBJECT_TYPE::MISC;
    }
    return Pro::OBJECT_TYPE::ITEM;
}

const char* protoMessageBlockKey(FissionProtoType type)
{
    switch (type) {
        case FissionProtoType::Item: return "item";
        case FissionProtoType::Critter: return "crit";
        case FissionProtoType::Scenery: return "scen";
        case FissionProtoType::Wall: return "wall";
        case FissionProtoType::Tile: return "tile";
        case FissionProtoType::Misc: return "misc";
    }
    return "item";
}

QString qString(const std::string& value)
{
    return QString::fromUtf8(value.data(), static_cast<qsizetype>(value.size()));
}

QString singleLineText(QString value)
{
    value.replace(QRegularExpression(QStringLiteral("[\\r\\n]+")), QStringLiteral(" "));
    return value.simplified();
}

std::string utf8String(const QString& value)
{
    const QByteArray bytes = value.toUtf8();
    return std::string(bytes.constData(), static_cast<std::size_t>(bytes.size()));
}

std::optional<fs::path> projectProtoPath(
    const project::Project& project,
    const FissionProtoDefinition& definition)
{
    const auto relativePath = project::fissionProtoRelativePath(definition.type, definition.protoName);
    if (!relativePath) {
        return std::nullopt;
    }
    const auto path = project.workspace().resolveContentPath(*relativePath);
    if (!path || !project.workspace().isSafeContentPath(*path)) {
        return std::nullopt;
    }
    return *path;
}

std::unique_ptr<Pro> readProjectProto(
    const project::Project& project,
    const FissionProtoDefinition& definition,
    std::string* error = nullptr)
{
    const auto path = projectProtoPath(project, definition);
    if (!path) {
        if (error != nullptr) *error = "The prototype file path is not safe inside the project workspace";
        return nullptr;
    }

    ProReader reader;
    std::unique_ptr<Pro> proto;
    try {
        proto = reader.openFile(*path);
    } catch (const std::exception& exception) {
        if (error != nullptr) *error = exception.what();
        return nullptr;
    }
    if (!proto || proto->type() != toObjectType(definition.type)) {
        if (error != nullptr) *error = "The project prototype file is missing, invalid, or has the wrong object type";
        return nullptr;
    }

    const uint32_t expectedPid = fission::makeProtoPid(
        project.descriptor().internalName, definition.protoName, toObjectType(definition.type));
    if (static_cast<uint32_t>(proto->header.PID) != expectedPid) {
        if (error != nullptr) *error = "The prototype's stored game ID does not match its project identity";
        return nullptr;
    }
    return proto;
}

bool writeProjectProto(
    const fs::path& path,
    const Pro& proto,
    std::string* error = nullptr)
{
    const std::string transactionId = project::generateProjectId();
    fs::path temporaryPath = path;
    temporaryPath += ".tmp." + transactionId;
    fs::path backupPath = path;
    backupPath += ".bak." + transactionId;

    try {
        {
            ProWriter writer;
            writer.openFile(temporaryPath, true);
            if (!writer.write(proto)) {
                std::error_code cleanupError;
                fs::remove(temporaryPath, cleanupError);
                if (error != nullptr) *error = "MUCK could not write the updated prototype file";
                return false;
            }
        }

        std::error_code ec;
        fs::rename(path, backupPath, ec);
        if (ec) {
            const std::string backupError = ec.message();
            std::error_code cleanupError;
            fs::remove(temporaryPath, cleanupError);
            if (error != nullptr) *error = "Could not preserve the existing prototype file: " + backupError;
            return false;
        }

        ec.clear();
        fs::rename(temporaryPath, path, ec);
        if (ec) {
            const std::string installError = ec.message();
            std::error_code restoreError;
            fs::rename(backupPath, path, restoreError);
            std::error_code cleanupError;
            fs::remove(temporaryPath, cleanupError);
            if (error != nullptr) {
                *error = restoreError
                    ? "Could not install the prototype or restore its backup: " + installError + "; " + restoreError.message()
                    : "Could not install the prototype; the previous file was restored: " + installError;
            }
            return false;
        }

        std::error_code cleanupError;
        fs::remove(backupPath, cleanupError);
        if (error != nullptr) error->clear();
        return true;
    } catch (const std::exception& exception) {
        std::error_code cleanupError;
        fs::remove(temporaryPath, cleanupError);
        if (error != nullptr) *error = exception.what();
        return false;
    }
}

std::optional<int> prototypeScriptIndex(const Pro& proto)
{
    uint32_t sid = MapScript::NONE;
    switch (proto.type()) {
    case Pro::OBJECT_TYPE::ITEM:
    case Pro::OBJECT_TYPE::CRITTER:
    case Pro::OBJECT_TYPE::SCENERY:
    case Pro::OBJECT_TYPE::WALL:
        sid = proto.commonItemData.SID;
        break;
    case Pro::OBJECT_TYPE::TILE:
        sid = proto.tileData.SID;
        break;
    case Pro::OBJECT_TYPE::MISC:
        return std::nullopt;
    }
    if (sid == MapScript::NONE) {
        return std::nullopt;
    }
    // FISSION prototype SIDs are raw zero-based program indices. Map-script
    // instance SIDs use a packed type/index value, but that format does not
    // apply to the SID stored in a .pro file.
    if (sid > static_cast<uint32_t>(std::numeric_limits<int>::max())) {
        return std::nullopt;
    }
    return static_cast<int>(sid);
}

void setPrototypeScriptIndex(Pro& proto, std::optional<int> programIndex)
{
    const uint32_t sid = programIndex
        ? static_cast<uint32_t>(*programIndex)
        : MapScript::NONE;
    switch (proto.type()) {
    case Pro::OBJECT_TYPE::ITEM:
    case Pro::OBJECT_TYPE::CRITTER:
    case Pro::OBJECT_TYPE::SCENERY:
    case Pro::OBJECT_TYPE::WALL:
        proto.commonItemData.SID = sid;
        break;
    case Pro::OBJECT_TYPE::TILE:
        proto.tileData.SID = sid;
        break;
    case Pro::OBJECT_TYPE::MISC:
        break;
    }
}

QStringList objectTypeChoices()
{
    return {
        QObject::tr("Item"),
        QObject::tr("Critter"),
        QObject::tr("Scenery"),
        QObject::tr("Wall"),
        QObject::tr("Tile"),
        QObject::tr("Miscellaneous")
    };
}

class NewObjectDialog final : public QDialog {
public:
    explicit NewObjectDialog(QWidget* parent)
        : QDialog(parent)
    {
        setWindowTitle(tr("New Object"));
        setModal(true);
        resize(480, 440);

        auto* layout = new QVBoxLayout(this);
        auto* form = new QFormLayout();

        _type = new QComboBox(this);
        const QStringList types = objectTypeChoices();
        for (int i = 0; i < types.size(); ++i) {
            _type->addItem(types[i], i);
        }
        form->addRow(tr("Object type:"), _type);

        _itemType = new QComboBox(this);
        _itemType->addItem(tr("Armor"), static_cast<int>(Pro::ITEM_TYPE::ARMOR));
        _itemType->addItem(tr("Container"), static_cast<int>(Pro::ITEM_TYPE::CONTAINER));
        _itemType->addItem(tr("Drug"), static_cast<int>(Pro::ITEM_TYPE::DRUG));
        _itemType->addItem(tr("Weapon"), static_cast<int>(Pro::ITEM_TYPE::WEAPON));
        _itemType->addItem(tr("Ammunition"), static_cast<int>(Pro::ITEM_TYPE::AMMO));
        _itemType->addItem(tr("Miscellaneous item"), static_cast<int>(Pro::ITEM_TYPE::MISC));
        _itemType->addItem(tr("Key"), static_cast<int>(Pro::ITEM_TYPE::KEY));
        _itemTypeLabel = new QLabel(tr("Item kind:"), this);
        form->addRow(_itemTypeLabel, _itemType);

        _fileName = new QLineEdit(this);
        _fileName->setPlaceholderText(tr("example_weapon"));
        _fileName->setValidator(new QRegularExpressionValidator(
            QRegularExpression(QStringLiteral("[A-Za-z0-9_]{1,127}")), _fileName));
        _fileName->setToolTip(tr("Letters, numbers and underscores only. Used as the object's file name."));
        form->addRow(tr("Object file name:"), _fileName);

        _displayName = new QLineEdit(this);
        form->addRow(tr("Display name:"), _displayName);

        _description = new QTextEdit(this);
        _description->setPlaceholderText(tr("Describe this object for players and other modders."));
        _description->setMaximumHeight(90);
        form->addRow(tr("Description:"), _description);

        layout->addLayout(form);
        auto* note = new QLabel(
            tr("After this information is entered, MUCK opens the object editor so you can set its Fallout properties."), this);
        note->setWordWrap(true);
        note->setObjectName(QStringLiteral("newObjectHelpLabel"));
        layout->addWidget(note);

        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
        buttons->button(QDialogButtonBox::Ok)->setText(tr("Continue to Properties"));
        connect(buttons, &QDialogButtonBox::accepted, this, [this] {
            if (_fileName->text().isEmpty()) {
                QMessageBox::warning(this, tr("Object Name Required"), tr("Enter a file name for this object."));
                _fileName->setFocus();
                return;
            }
            if (_displayName->text().trimmed().isEmpty()) {
                QMessageBox::warning(this, tr("Display Name Required"), tr("Enter the name that players will see."));
                _displayName->setFocus();
                return;
            }
            accept();
        });
        connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
        layout->addWidget(buttons);

        connect(_type, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this] {
            _itemType->setVisible(_type->currentData().toInt() == static_cast<int>(FissionProtoType::Item));
            _itemTypeLabel->setVisible(_type->currentData().toInt() == static_cast<int>(FissionProtoType::Item));
        });
        _itemType->setVisible(true);
    }

    FissionProtoDefinition definition() const
    {
        FissionProtoDefinition result;
        result.type = static_cast<FissionProtoType>(_type->currentData().toInt());
        result.protoName = utf8String(_fileName->text().trimmed());
        result.displayName = utf8String(_displayName->text().trimmed());
        result.description = utf8String(singleLineText(_description->toPlainText()));
        return result;
    }

    Pro::ITEM_TYPE itemSubtype() const
    {
        return static_cast<Pro::ITEM_TYPE>(_itemType->currentData().toInt());
    }

private:
    QComboBox* _type = nullptr;
    QComboBox* _itemType = nullptr;
    QLabel* _itemTypeLabel = nullptr;
    QLineEdit* _fileName = nullptr;
    QLineEdit* _displayName = nullptr;
    QTextEdit* _description = nullptr;
};

class EditObjectTextDialog final : public QDialog {
public:
    EditObjectTextDialog(const FissionProtoDefinition& definition, QWidget* parent)
        : QDialog(parent)
    {
        setWindowTitle(tr("Object Name and Description"));
        auto* layout = new QVBoxLayout(this);
        auto* form = new QFormLayout();
        _displayName = new QLineEdit(qString(definition.displayName), this);
        _description = new QTextEdit(this);
        _description->setPlainText(qString(definition.description));
        _description->setMaximumHeight(110);
        form->addRow(tr("Display name:"), _displayName);
        form->addRow(tr("Description:"), _description);
        layout->addLayout(form);
        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, this);
        connect(buttons, &QDialogButtonBox::accepted, this, [this] {
            if (_displayName->text().trimmed().isEmpty()) {
                QMessageBox::warning(this, tr("Display Name Required"), tr("Enter the name that players will see."));
                return;
            }
            accept();
        });
        connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
        layout->addWidget(buttons);
    }

    std::string displayName() const { return utf8String(_displayName->text().trimmed()); }
    std::string description() const { return utf8String(singleLineText(_description->toPlainText())); }

private:
    QLineEdit* _displayName = nullptr;
    QTextEdit* _description = nullptr;
};

} // namespace

FissionPrototypeProjectDialog::FissionPrototypeProjectDialog(
    const project::Project& project,
    FissionProtoProject protoProject,
    resource::GameResources& resources,
    QWidget* parent)
    : QDialog(parent)
    , _project(project)
    , _protoProject(std::move(protoProject))
    , _resources(resources)
{
    setWindowTitle(tr("Objects in This Mod"));
    setModal(true);
    resize(760, 500);
    if (!migrateLegacyProjectProperties()) {
        setEnabled(false);
    }
    setupUi();
    refreshObjectList();
}

void FissionPrototypeProjectDialog::setupUi()
{
    auto* layout = new QVBoxLayout(this);
    auto* intro = new QLabel(
        tr("Create and edit the items, creatures and other objects used by this mod. MUCK handles their game IDs and supporting files."), this);
    intro->setWordWrap(true);
    layout->addWidget(intro);

    _objectTree = new QTreeWidget(this);
    _objectTree->setObjectName(QStringLiteral("fissionObjectTree"));
    _objectTree->setColumnCount(5);
    _objectTree->setHeaderLabels({ tr("Type"), tr("Object name"), tr("File"), tr("Script"), tr("AI Packet") });
    _objectTree->setRootIsDecorated(false);
    _objectTree->setAlternatingRowColors(true);
    _objectTree->setSelectionMode(QAbstractItemView::SingleSelection);
    _objectTree->header()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    _objectTree->header()->setSectionResizeMode(1, QHeaderView::Stretch);
    _objectTree->header()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    _objectTree->header()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
    _objectTree->header()->setSectionResizeMode(4, QHeaderView::ResizeToContents);
    connect(_objectTree, &QTreeWidget::itemSelectionChanged, this, &FissionPrototypeProjectDialog::updateSelection);
    connect(_objectTree, &QTreeWidget::itemDoubleClicked, this, [this] { editSelectedProperties(); });
    layout->addWidget(_objectTree, 1);

    auto* actions = new QHBoxLayout();
    auto* newButton = new QPushButton(tr("New Object..."), this);
    newButton->setObjectName(QStringLiteral("newFissionObjectButton"));
    connect(newButton, &QPushButton::clicked, this, &FissionPrototypeProjectDialog::createObject);
    actions->addWidget(newButton);

    _editPropertiesButton = new QPushButton(tr("Edit Properties..."), this);
    _editPropertiesButton->setObjectName(QStringLiteral("editFissionObjectPropertiesButton"));
    connect(_editPropertiesButton, &QPushButton::clicked, this, &FissionPrototypeProjectDialog::editSelectedProperties);
    actions->addWidget(_editPropertiesButton);

    _editTextButton = new QPushButton(tr("Edit Name and Description..."), this);
    _editTextButton->setObjectName(QStringLiteral("editFissionObjectTextButton"));
    connect(_editTextButton, &QPushButton::clicked, this, &FissionPrototypeProjectDialog::editSelectedText);
    actions->addWidget(_editTextButton);
    actions->addStretch();
    layout->addLayout(actions);

    auto* scriptActions = new QHBoxLayout();
    _assignScriptButton = new QPushButton(tr("Assign Script..."), this);
    _assignScriptButton->setObjectName(QStringLiteral("assignFissionObjectScriptButton"));
    connect(_assignScriptButton, &QPushButton::clicked, this, &FissionPrototypeProjectDialog::assignScriptToSelectedObject);
    scriptActions->addWidget(_assignScriptButton);

    _clearScriptButton = new QPushButton(tr("Clear Script"), this);
    _clearScriptButton->setObjectName(QStringLiteral("clearFissionObjectScriptButton"));
    connect(_clearScriptButton, &QPushButton::clicked, this, &FissionPrototypeProjectDialog::clearScriptFromSelectedObject);
    scriptActions->addWidget(_clearScriptButton);
    scriptActions->addStretch();
    layout->addLayout(scriptActions);

    auto* aiActions = new QHBoxLayout();
    _manageAiPacketsButton = new QPushButton(tr("Manage AI Packets..."), this);
    _manageAiPacketsButton->setObjectName(QStringLiteral("manageFissionAiPacketsButton"));
    connect(_manageAiPacketsButton, &QPushButton::clicked, this, &FissionPrototypeProjectDialog::manageAiPackets);
    aiActions->addWidget(_manageAiPacketsButton);

    _assignAiPacketButton = new QPushButton(tr("Assign AI Packet..."), this);
    _assignAiPacketButton->setObjectName(QStringLiteral("assignFissionObjectAiPacketButton"));
    connect(_assignAiPacketButton, &QPushButton::clicked, this, &FissionPrototypeProjectDialog::assignAiPacketToSelectedObject);
    aiActions->addWidget(_assignAiPacketButton);

    _clearAiPacketButton = new QPushButton(tr("Reset AI Packet"), this);
    _clearAiPacketButton->setToolTip(tr("Set the critter's AI packet number to 0."));
    _clearAiPacketButton->setObjectName(QStringLiteral("clearFissionObjectAiPacketButton"));
    connect(_clearAiPacketButton, &QPushButton::clicked, this, &FissionPrototypeProjectDialog::clearAiPacketFromSelectedObject);
    aiActions->addWidget(_clearAiPacketButton);
    aiActions->addStretch();
    layout->addLayout(aiActions);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttons);
}

void FissionPrototypeProjectDialog::refreshObjectList(int selectedIndex)
{
    _objectTree->clear();
    for (std::size_t index = 0; index < _protoProject.prototypes.size(); ++index) {
        const FissionProtoDefinition& definition = _protoProject.prototypes[index];
        auto* item = new QTreeWidgetItem(_objectTree);
        item->setText(0, tr(protoTypeLabel(definition.type)));
        item->setText(1, qString(definition.displayName));
        item->setText(2, qString(definition.protoName) + QStringLiteral(".pro"));

        const auto showOmittedScript = [&] {
            const project::FissionProtoScriptOmission& omission = *definition.omittedScript;
            const QString scriptName = omission.sourceName.empty()
                ? tr("script index %1").arg(static_cast<qulonglong>(omission.sourceIndex))
                : qString(omission.sourceName);
            item->setText(3, tr("Omitted: %1").arg(scriptName));
            const QString sourceStatus = omission.sourceAvailable
                ? tr("SSL source found.")
                : tr("SSL source not found.");
            item->setToolTip(3, tr("The original script '%1' (source index %2) was deliberately omitted. %3\n\nReason: %4")
                .arg(scriptName)
                .arg(static_cast<qulonglong>(omission.sourceIndex))
                .arg(sourceStatus, qString(omission.reason)));
        };

        std::string error;
        const auto proto = readProjectProto(_project, definition, &error);
        if (!proto) {
            item->setText(3, tr("Unavailable"));
            item->setText(4, tr("Unavailable"));
            item->setToolTip(2, qString(error));
            if (definition.omittedScript) {
                showOmittedScript();
            }
        } else {
            const auto scriptIndex = prototypeScriptIndex(*proto);
            if (scriptIndex) {
                const auto script = _resources.fissionScript(*scriptIndex);
                if (script) {
                    item->setText(3, qString(script->name));
                    item->setToolTip(3, tr("FISSION program index: %1\nCompiled .int: %2")
                        .arg(*scriptIndex)
                        .arg(script->programAvailable ? tr("Available") : tr("Missing")));
                } else {
                    item->setText(3, tr("Unresolved (%1)").arg(*scriptIndex));
                    item->setToolTip(3, tr("The .pro file refers to FISSION program index %1, but that script is not present in the active catalogue.")
                        .arg(*scriptIndex));
                }
            } else if (definition.omittedScript) {
                showOmittedScript();
            } else {
                item->setText(3, tr("None"));
            }

            if (definition.type == FissionProtoType::Critter) {
                const uint32_t packetNumber = proto->critterData.aiPacket;
                const auto packet = packetNumber <= static_cast<uint32_t>(std::numeric_limits<int>::max())
                    ? _resources.fissionAiPacket(static_cast<int>(packetNumber))
                    : std::nullopt;
                if (packet) {
                    item->setText(4, qString(packet->packet.name));
                    item->setToolTip(4, tr("FISSION packet number: %1\nSource: %2")
                        .arg(packet->packet.packetNum)
                        .arg(packet->vanilla ? tr("Target") : qString(packet->modName)));
                } else if (packetNumber == 0) {
                    item->setText(4, tr("Default (0)"));
                } else {
                    item->setText(4, tr("Unresolved (%1)").arg(packetNumber));
                    item->setToolTip(4, tr("The .pro file refers to an AI packet that is not present in the active target, dependencies or project."));
                }
            } else {
                item->setText(4, tr("Not applicable"));
            }
        }

        item->setData(0, Qt::UserRole, static_cast<qulonglong>(index));
        if (static_cast<int>(index) == selectedIndex) {
            _objectTree->setCurrentItem(item);
        }
    }
    updateSelection();
}

int FissionPrototypeProjectDialog::selectedObjectIndex() const
{
    const QTreeWidgetItem* item = _objectTree->currentItem();
    if (item == nullptr) {
        return -1;
    }
    const qulonglong index = item->data(0, Qt::UserRole).toULongLong();
    if (index >= _protoProject.prototypes.size()) {
        return -1;
    }
    return static_cast<int>(index);
}

void FissionPrototypeProjectDialog::updateSelection()
{
    const int index = selectedObjectIndex();
    const bool selected = index >= 0;
    _editPropertiesButton->setEnabled(selected);
    _editTextButton->setEnabled(selected);

    if (!selected) {
        _assignScriptButton->setEnabled(false);
        _clearScriptButton->setEnabled(false);
        _assignAiPacketButton->setEnabled(false);
        _clearAiPacketButton->setEnabled(false);
        return;
    }

    const FissionProtoDefinition& definition = _protoProject.prototypes[static_cast<std::size_t>(index)];
    std::string error;
    const auto proto = readProjectProto(_project, definition, &error);
    const bool supportsScript = definition.type != FissionProtoType::Misc && proto != nullptr;
    _assignScriptButton->setEnabled(supportsScript);
    _clearScriptButton->setEnabled(supportsScript && prototypeScriptIndex(*proto).has_value());

    const bool supportsAi = definition.type == FissionProtoType::Critter && proto != nullptr;
    _assignAiPacketButton->setEnabled(supportsAi);
    _clearAiPacketButton->setEnabled(supportsAi && proto->critterData.aiPacket != 0);
}

bool FissionPrototypeProjectDialog::migrateLegacyProjectProperties()
{
    bool hasLegacyData = false;
    for (const FissionProtoDefinition& definition : _protoProject.prototypes) {
        hasLegacyData = hasLegacyData || definition.legacyProperties.fid.has_value()
            || definition.legacyProperties.inventoryFid.has_value() || definition.legacyProperties.aiPacket.has_value()
            || definition.legacyProperties.script.has_value() || definition.legacyProperties.maleFid.has_value()
            || definition.legacyProperties.femaleFid.has_value();
    }
    if (!hasLegacyData) {
        if (!_protoProject.needsLegacyMigration) {
            return true;
        }

        // Upgrade older metadata and regenerate name-only registration lists
        // even when the old project did not use any list-line properties.
        _protoProject.needsLegacyMigration = false;
        std::string error;
        if (!project::FissionProtoProjectStore::save(_project, _protoProject, &error)) {
            QtDialogs::showError(this, tr("Could Not Upgrade Prototype Metadata"), qString(error));
            return false;
        }
        _resources.files().refresh();
        _resources.clearCaches();
        _changed = true;
        return true;
    }

    for (FissionProtoDefinition& definition : _protoProject.prototypes) {
        const project::FissionProtoLegacyProperties& legacy = definition.legacyProperties;
        if (!legacy.fid && !legacy.inventoryFid && !legacy.aiPacket && !legacy.script
            && !legacy.maleFid && !legacy.femaleFid) {
            continue;
        }

        std::string error;
        auto proto = readProjectProto(_project, definition, &error);
        if (!proto) {
            QtDialogs::showError(this, tr("Could Not Migrate Prototype Properties"),
                qString(definition.protoName + ": " + error));
            return false;
        }

        const bool hasArmorArt = legacy.maleFid || legacy.femaleFid;
        if ((legacy.fid && *legacy.fid < 0)
            || (legacy.inventoryFid && *legacy.inventoryFid < 0)
            || (legacy.aiPacket && *legacy.aiPacket < 0)
            || (legacy.script && *legacy.script < 0)
            || (legacy.maleFid && *legacy.maleFid < 0)
            || (legacy.femaleFid && *legacy.femaleFid < 0)) {
            QtDialogs::showError(this, tr("Could Not Migrate Prototype Properties"),
                tr("The legacy properties for '%1' contain a negative value.").arg(qString(definition.protoName)));
            return false;
        }
        if ((legacy.inventoryFid && definition.type != FissionProtoType::Item)
            || (legacy.aiPacket && definition.type != FissionProtoType::Critter)
            || (legacy.script && definition.type == FissionProtoType::Misc)
            || (hasArmorArt && (definition.type != FissionProtoType::Item
                || proto->itemType() != Pro::ITEM_TYPE::ARMOR))) {
            QtDialogs::showError(this, tr("Could Not Migrate Prototype Properties"),
                tr("The legacy properties for '%1' do not match the type of its .pro file.")
                    .arg(qString(definition.protoName)));
            return false;
        }

        fission::FissionProtoOverrides runtimeOverrides;
        runtimeOverrides.fid = legacy.fid;
        runtimeOverrides.inventoryFid = legacy.inventoryFid;
        runtimeOverrides.aiPacket = legacy.aiPacket;
        runtimeOverrides.script = legacy.script;
        runtimeOverrides.maleFid = legacy.maleFid;
        runtimeOverrides.femaleFid = legacy.femaleFid;

        fission::FissionProtoLoadOptions options;
        options.artExists = [this](uint32_t fid) {
            try {
                return !_resources.frmResolver().resolve(fid).empty();
            } catch (...) {
                return false;
            }
        };
        try {
            fission::applyFissionProtoOverrides(*proto, runtimeOverrides, options);
        } catch (const std::exception& exception) {
            QtDialogs::showError(this, tr("Could Not Migrate Prototype Properties"),
                tr("%1: %2").arg(qString(definition.protoName), qString(exception.what())));
            return false;
        }

        const auto path = projectProtoPath(_project, definition);
        if (!path || !writeProjectProto(*path, *proto, &error)) {
            QtDialogs::showError(this, tr("Could Not Migrate Prototype Properties"),
                tr("%1: %2").arg(qString(definition.protoName),
                    qString(error.empty() ? "Could not determine the project prototype path" : error)));
            return false;
        }
        definition.legacyProperties = {};
    }

    _protoProject.needsLegacyMigration = false;
    std::string error;
    if (!project::FissionProtoProjectStore::save(_project, _protoProject, &error)) {
        QtDialogs::showError(this, tr("Could Not Finish Prototype Migration"), qString(error));
        return false;
    }

    _resources.files().refresh();
    _resources.clearCaches();
    _changed = true;
    return true;
}

bool FissionPrototypeProjectDialog::saveProjectData(FissionProtoProject updated)
{
    std::string error;
    if (!project::FissionProtoProjectStore::save(_project, updated, &error)) {
        QtDialogs::showError(this, tr("Could Not Save Objects"), qString(error));
        return false;
    }
    _protoProject = std::move(updated);
    _changed = true;
    return true;
}

void FissionPrototypeProjectDialog::createObject()
{
    NewObjectDialog newDialog(this);
    if (newDialog.exec() != QDialog::Accepted) {
        return;
    }

    FissionProtoDefinition definition = newDialog.definition();
    FissionProtoProject candidate = _protoProject;
    candidate.prototypes.push_back(definition);
    const auto issues = project::validateFissionProtoProject(_project.descriptor(), candidate);
    if (!issues.empty()) {
        QtDialogs::showError(this, tr("Object Cannot Be Created"),
            qString(issues.front().message));
        return;
    }

    const auto relativePath = project::fissionProtoRelativePath(definition.type, definition.protoName);
    if (!relativePath) {
        QtDialogs::showError(this, tr("Object Cannot Be Created"), tr("Could not determine the object's project path."));
        return;
    }
    const auto objectPath = _project.workspace().resolveContentPath(*relativePath);
    if (!objectPath || !_project.workspace().isSafeContentPath(*objectPath)) {
        QtDialogs::showError(this, tr("Object Cannot Be Created"), tr("The object path is not safe inside the project folder."));
        return;
    }
    std::error_code ec;
    if (fs::exists(*objectPath, ec) || ec) {
        QtDialogs::showError(this, tr("Object Already Exists"),
            tr("A file with this name already exists in the project. Choose a different object file name."));
        return;
    }

    const std::size_t localIndex = static_cast<std::size_t>(std::count_if(
        _protoProject.prototypes.begin(), _protoProject.prototypes.end(), [&definition](const FissionProtoDefinition& existing) {
            return existing.type == definition.type;
        }));
    const uint32_t blockBase = fission::makeMessageBlockBaseId(
        fission::MessageBlockType::PROTO, _project.descriptor().internalName,
        protoMessageBlockKey(definition.type));
    if (blockBase == 0) {
        QtDialogs::showError(this, tr("Object Cannot Be Created"), tr("MUCK could not allocate the object's name and description IDs."));
        return;
    }

    auto pro = std::make_shared<Pro>(*objectPath);
    pro->header.PID = fission::makeProtoPid(
        _project.descriptor().internalName, definition.protoName, toObjectType(definition.type));
    pro->header.message_id = blockBase + static_cast<uint32_t>(localIndex * 2);
    if (definition.type == FissionProtoType::Item) {
        pro->initializeFissionItemDefaults(newDialog.itemSubtype());
    } else if (definition.type == FissionProtoType::Critter) {
        pro->initializeFissionCritterDefaults();
    } else if (definition.type == FissionProtoType::Scenery) {
        pro->initializeFissionSceneryDefaults();
    } else if (definition.type == FissionProtoType::Wall) {
        pro->initializeFissionWallDefaults();
    } else if (definition.type == FissionProtoType::Tile) {
        pro->initializeFissionTileDefaults();
    } else if (definition.type == FissionProtoType::Misc) {
        pro->initializeFissionMiscDefaults();
    }
    setPrototypeScriptIndex(*pro, std::nullopt);

    ProEditorDialog editor(_resources, pro, *objectPath,
        qString(definition.displayName), qString(definition.description), this);
    if (editor.exec() != QDialog::Accepted) {
        return;
    }

    if (!saveProjectData(std::move(candidate))) {
        fs::remove(*objectPath, ec);
        return;
    }

    refreshObjectList(static_cast<int>(_protoProject.prototypes.size()) - 1);
}

void FissionPrototypeProjectDialog::editSelectedProperties()
{
    const int index = selectedObjectIndex();
    if (index < 0) {
        return;
    }
    const FissionProtoDefinition& definition = _protoProject.prototypes[static_cast<std::size_t>(index)];
    const auto relativePath = project::fissionProtoRelativePath(definition.type, definition.protoName);
    if (!relativePath) {
        return;
    }
    const auto objectPath = _project.workspace().resolveContentPath(*relativePath);
    if (!objectPath || !_project.workspace().isSafeContentPath(*objectPath)) {
        QtDialogs::showError(this, tr("Could Not Open Object"), tr("The object file path is not safe inside the project folder."));
        return;
    }

    try {
        ProReader reader;
        auto pro = reader.openFile(*objectPath);
        if (!pro || pro->type() != toObjectType(definition.type)) {
            QtDialogs::showError(this, tr("Could Not Open Object"), tr("The object file is invalid or its type does not match the project."));
            return;
        }
        const uint32_t expectedPid = fission::makeProtoPid(
            _project.descriptor().internalName, definition.protoName, toObjectType(definition.type));
        if (static_cast<uint32_t>(pro->header.PID) != expectedPid) {
            QtDialogs::showError(this, tr("Object ID Does Not Match"),
                tr("This object's stored game ID does not match its name in the project. The file was left unchanged."));
            return;
        }
        ProEditorDialog editor(_resources, std::shared_ptr<Pro>(pro.release()), *objectPath,
            qString(definition.displayName), qString(definition.description), this);
        if (editor.exec() == QDialog::Accepted) {
            _resources.files().refresh();
            _resources.clearCaches();
            _changed = true;
            refreshObjectList(index);
        }
    } catch (const std::exception& exception) {
        QtDialogs::showError(this, tr("Could Not Open Object"), qString(exception.what()));
    }
}


void FissionPrototypeProjectDialog::assignScriptToSelectedObject()
{
    const int index = selectedObjectIndex();
    if (index < 0) {
        return;
    }

    const FissionProtoDefinition& definition = _protoProject.prototypes[static_cast<std::size_t>(index)];
    if (definition.type == FissionProtoType::Misc) {
        return;
    }

    const std::vector<ScriptSelectorDialog::Entry> entries = ScriptSelectorDialog::buildEntries(_resources);
    if (entries.empty()) {
        QtDialogs::showError(this, tr("No Scripts Available"),
            tr("MUCK could not find any registered scripts in the active target, dependencies or project."));
        return;
    }

    std::string error;
    auto proto = readProjectProto(_project, definition, &error);
    if (!proto) {
        QtDialogs::showError(this, tr("Could Not Open Object"), qString(error));
        return;
    }
    const int currentRuntimeIndex = prototypeScriptIndex(*proto).value_or(-1);
    ScriptSelectorDialog selector(entries, currentRuntimeIndex, this);
    if (selector.exec() != QDialog::Accepted) {
        return;
    }

    const int selectedRuntimeIndex = selector.selectedIndex();
    if (selectedRuntimeIndex < 0) {
        return;
    }
    setPrototypeScriptIndex(*proto, selectedRuntimeIndex);
    const auto path = projectProtoPath(_project, definition);
    if (!path || !writeProjectProto(*path, *proto, &error)) {
        QtDialogs::showError(this, tr("Could Not Save Script"),
            qString(error.empty() ? "Could not determine the project prototype path" : error));
        return;
    }

    if (definition.omittedScript) {
        FissionProtoProject updated = _protoProject;
        updated.prototypes[static_cast<std::size_t>(index)].omittedScript.reset();
        std::string metadataError;
        if (project::FissionProtoProjectStore::save(_project, updated, &metadataError)) {
            _protoProject = std::move(updated);
        } else {
            QtDialogs::showError(this, tr("Script Was Saved"),
                tr("The script was written into the .pro file, but MUCK could not clear its old omission note: %1")
                    .arg(qString(metadataError)));
        }
    }

    _resources.files().refresh();
    _resources.clearCaches();
    _changed = true;
    refreshObjectList(index);
}

void FissionPrototypeProjectDialog::clearScriptFromSelectedObject()
{
    const int index = selectedObjectIndex();
    if (index < 0) {
        return;
    }

    const FissionProtoDefinition& definition = _protoProject.prototypes[static_cast<std::size_t>(index)];
    if (definition.type == FissionProtoType::Misc) {
        return;
    }
    std::string error;
    auto proto = readProjectProto(_project, definition, &error);
    if (!proto) {
        QtDialogs::showError(this, tr("Could Not Open Object"), qString(error));
        return;
    }
    if (!prototypeScriptIndex(*proto) && !definition.omittedScript) {
        return;
    }
    setPrototypeScriptIndex(*proto, std::nullopt);
    const auto path = projectProtoPath(_project, definition);
    if (!path || !writeProjectProto(*path, *proto, &error)) {
        QtDialogs::showError(this, tr("Could Not Clear Script"),
            qString(error.empty() ? "Could not determine the project prototype path" : error));
        return;
    }

    if (definition.omittedScript) {
        FissionProtoProject updated = _protoProject;
        updated.prototypes[static_cast<std::size_t>(index)].omittedScript.reset();
        std::string metadataError;
        if (project::FissionProtoProjectStore::save(_project, updated, &metadataError)) {
            _protoProject = std::move(updated);
        }
    }
    _resources.files().refresh();
    _resources.clearCaches();
    _changed = true;
    refreshObjectList(index);
}

void FissionPrototypeProjectDialog::manageAiPackets()
{
    const int selectedIndex = selectedObjectIndex();
    FissionAiPacketProjectDialog dialog(_project, _resources, this);
    (void)dialog.exec();
    if (dialog.changed()) {
        _resources.files().refresh();
        _resources.clearCaches();
        _changed = true;
        refreshObjectList(selectedIndex);
    }
}

void FissionPrototypeProjectDialog::assignAiPacketToSelectedObject()
{
    const int index = selectedObjectIndex();
    if (index < 0) {
        return;
    }
    const FissionProtoDefinition& definition = _protoProject.prototypes[static_cast<std::size_t>(index)];
    if (definition.type != FissionProtoType::Critter) {
        return;
    }

    std::string error;
    auto proto = readProjectProto(_project, definition, &error);
    if (!proto) {
        QtDialogs::showError(this, tr("Could Not Open Object"), qString(error));
        return;
    }

    const std::vector<fission::FissionAiPacketEntry> packets = _resources.fissionAiPackets();
    if (packets.empty()) {
        QtDialogs::showError(this, tr("No AI Packets Available"),
            tr("MUCK could not find any complete combat-AI packets in the active target, dependencies or project."));
        return;
    }

    std::vector<std::size_t> order(packets.size());
    for (std::size_t packetIndex = 0; packetIndex < order.size(); ++packetIndex) {
        order[packetIndex] = packetIndex;
    }
    std::sort(order.begin(), order.end(), [&packets](std::size_t left, std::size_t right) {
        if (packets[left].packet.name != packets[right].packet.name) {
            return packets[left].packet.name < packets[right].packet.name;
        }
        if (packets[left].modName != packets[right].modName) {
            return packets[left].modName < packets[right].modName;
        }
        return packets[left].packet.packetNum < packets[right].packet.packetNum;
    });

    QStringList labels;
    int currentIndex = -1;
    for (std::size_t listIndex = 0; listIndex < order.size(); ++listIndex) {
        const auto& packet = packets[order[listIndex]];
        const QString source = packet.vanilla ? tr("Target") : qString(packet.modName);
        labels.push_back(tr("%1  [%2]  (%3)")
            .arg(qString(packet.packet.name), source)
            .arg(packet.packet.packetNum));
        if (proto->critterData.aiPacket == static_cast<uint32_t>(packet.packet.packetNum)) {
            currentIndex = static_cast<int>(listIndex);
        }
    }

    bool accepted = false;
    const QString selected = QInputDialog::getItem(
        this, tr("Assign AI Packet"), tr("Choose the combat behaviour for this critter:"),
        labels, std::max(0, currentIndex), false, &accepted);
    if (!accepted) {
        return;
    }
    const int selectedListIndex = labels.indexOf(selected);
    if (selectedListIndex < 0 || static_cast<std::size_t>(selectedListIndex) >= order.size()) {
        return;
    }

    proto->critterData.aiPacket = static_cast<uint32_t>(
        packets[order[static_cast<std::size_t>(selectedListIndex)]].packet.packetNum);
    const auto path = projectProtoPath(_project, definition);
    if (!path || !writeProjectProto(*path, *proto, &error)) {
        QtDialogs::showError(this, tr("Could Not Save AI Packet"),
            qString(error.empty() ? "Could not determine the project prototype path" : error));
        return;
    }

    _resources.files().refresh();
    _resources.clearCaches();
    _changed = true;
    refreshObjectList(index);
}

void FissionPrototypeProjectDialog::clearAiPacketFromSelectedObject()
{
    const int index = selectedObjectIndex();
    if (index < 0) {
        return;
    }
    const FissionProtoDefinition& definition = _protoProject.prototypes[static_cast<std::size_t>(index)];
    if (definition.type != FissionProtoType::Critter) {
        return;
    }
    std::string error;
    auto proto = readProjectProto(_project, definition, &error);
    if (!proto) {
        QtDialogs::showError(this, tr("Could Not Open Object"), qString(error));
        return;
    }
    if (proto->critterData.aiPacket == 0) {
        return;
    }
    // Packet zero is the engine's neutral/default AI packet value.
    proto->critterData.aiPacket = 0;
    const auto path = projectProtoPath(_project, definition);
    if (!path || !writeProjectProto(*path, *proto, &error)) {
        QtDialogs::showError(this, tr("Could Not Reset AI Packet"),
            qString(error.empty() ? "Could not determine the project prototype path" : error));
        return;
    }
    _resources.files().refresh();
    _resources.clearCaches();
    _changed = true;
    refreshObjectList(index);
}

void FissionPrototypeProjectDialog::editSelectedText()
{
    const int index = selectedObjectIndex();
    if (index < 0) {
        return;
    }

    FissionProtoProject updated = _protoProject;
    EditObjectTextDialog dialog(updated.prototypes[static_cast<std::size_t>(index)], this);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    updated.prototypes[static_cast<std::size_t>(index)].displayName = dialog.displayName();
    updated.prototypes[static_cast<std::size_t>(index)].description = dialog.description();
    const auto issues = project::validateFissionProtoProject(_project.descriptor(), updated);
    if (!issues.empty()) {
        QtDialogs::showError(this, tr("Object Text Cannot Be Saved"), qString(issues.front().message));
        return;
    }
    const int selectedIndex = index;
    if (saveProjectData(std::move(updated))) {
        refreshObjectList(selectedIndex);
    }
}

} // namespace geck
