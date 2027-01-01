#include "FissionAiPacketProjectDialog.h"

#include "fission/FissionAiRegistry.h"
#include "fission/FissionIds.h"
#include "format/pro/Pro.h"
#include "project/FissionAiProjectStore.h"
#include "project/FissionProtoProjectStore.h"
#include "reader/pro/ProReader.h"
#include "resource/GameResources.h"
#include "ui/QtDialogs.h"

#include <QAbstractItemView>
#include <QComboBox>
#include <QByteArray>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QTableWidget>
#include <QTreeWidget>
#include <QTreeWidgetItem>
#include <QVBoxLayout>

#include <algorithm>
#include <cstdint>
#include <exception>
#include <optional>
#include <filesystem>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace geck {
namespace {

QString qString(const std::string& value)
{
    return QString::fromUtf8(value.data(), static_cast<qsizetype>(value.size()));
}

std::string utf8String(const QString& value)
{
    const QByteArray bytes = value.toUtf8();
    return std::string(bytes.constData(), static_cast<std::size_t>(bytes.size()));
}

std::string lowerAscii(std::string_view value)
{
    std::string result;
    result.reserve(value.size());
    for (unsigned char ch : value) {
        if (ch >= 'A' && ch <= 'Z') {
            ch = static_cast<unsigned char>(ch + ('a' - 'A'));
        }
        result.push_back(static_cast<char>(ch));
    }
    return result;
}

QString packetSourceLabel(const fission::FissionAiPacketEntry& entry)
{
    return entry.vanilla ? QObject::tr("Target") : QObject::tr("%1").arg(qString(entry.modName));
}

struct ProjectPacketUse {
    bool used = false;
    std::string prototypeName;
    std::string error;
};

ProjectPacketUse findProjectPacketUse(const project::Project& project, int packetNumber)
{
    ProjectPacketUse result;
    const auto definitions = project::FissionProtoProjectStore::load(project, &result.error);
    if (!definitions) {
        return result;
    }

    for (const project::FissionProtoDefinition& definition : definitions->prototypes) {
        if (definition.type != project::FissionProtoType::Critter) {
            continue;
        }
        const auto relativePath = project::fissionProtoRelativePath(definition.type, definition.protoName);
        const auto path = relativePath ? project.workspace().resolveContentPath(*relativePath) : std::nullopt;
        if (!path || !project.workspace().isSafeContentPath(*path)) {
            result.error = "The project prototype path is not safe: " + definition.protoName;
            return result;
        }

        try {
            ProReader reader;
            const auto proto = reader.openFile(*path);
            const uint32_t expectedPid = fission::makeProtoPid(
                project.descriptor().internalName, definition.protoName, Pro::OBJECT_TYPE::CRITTER);
            if (!proto || proto->type() != Pro::OBJECT_TYPE::CRITTER
                || static_cast<uint32_t>(proto->header.PID) != expectedPid) {
                result.error = "The project critter prototype is missing, invalid, or has an unexpected game ID: "
                    + definition.protoName;
                return result;
            }
            if (proto->critterData.aiPacket == static_cast<uint32_t>(packetNumber)) {
                result.used = true;
                result.prototypeName = definition.protoName;
                return result;
            }
        } catch (const std::exception& exception) {
            result.error = "Could not inspect project critter '" + definition.protoName + "': " + exception.what();
            return result;
        }
    }
    return result;
}

class NewAiPacketDialog final : public QDialog {
public:
    NewAiPacketDialog(
        const std::vector<fission::FissionAiPacketEntry>& templates,
        QWidget* parent)
        : QDialog(parent)
        , _templates(templates)
    {
        setWindowTitle(tr("New AI Packet"));
        setModal(true);
        resize(520, 160);

        auto* layout = new QVBoxLayout(this);
        auto* form = new QFormLayout();
        _name = new QLineEdit(this);
        _name->setObjectName(QStringLiteral("newFissionAiPacketName"));
        form->addRow(tr("Packet name:"), _name);

        _template = new QComboBox(this);
        _template->setObjectName(QStringLiteral("fissionAiPacketTemplate"));
        for (std::size_t index = 0; index < _templates.size(); ++index) {
            const auto& entry = _templates[index];
            const QString label = QStringLiteral("%1  [%2]  (%3)")
                .arg(qString(entry.packet.name), packetSourceLabel(entry))
                .arg(entry.packet.packetNum);
            _template->addItem(label, static_cast<qulonglong>(index));
        }
        form->addRow(tr("Copy settings from:"), _template);
        layout->addLayout(form);

        auto* hint = new QLabel(
            tr("A new packet starts as a copy of an existing packet so all required FISSION settings are retained. You can then change its settings."), this);
        hint->setWordWrap(true);
        layout->addWidget(hint);

        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
        buttons->button(QDialogButtonBox::Ok)->setText(tr("Continue"));
        connect(buttons, &QDialogButtonBox::accepted, this, [this] {
            if (_name->text().trimmed().isEmpty()) {
                QtDialogs::showError(this, tr("Packet Name Required"), tr("Enter a name for the new AI packet."));
                return;
            }
            accept();
        });
        connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
        layout->addWidget(buttons);
    }

    [[nodiscard]] project::FissionAiPacketDefinition definition() const
    {
        project::FissionAiPacketDefinition result;
        result.name = utf8String(_name->text().trimmed());
        bool ok = false;
        const qulonglong index = _template->currentData().toULongLong(&ok);
        if (ok && index < _templates.size()) {
            result.fields = _templates[static_cast<std::size_t>(index)].fields;
        }
        result.fields.erase("packet_num");
        return result;
    }

private:
    const std::vector<fission::FissionAiPacketEntry>& _templates;
    QLineEdit* _name = nullptr;
    QComboBox* _template = nullptr;
};

class EditAiPacketDialog final : public QDialog {
public:
    EditAiPacketDialog(
        const project::FissionAiPacketDefinition& definition,
        const std::string& modName,
        QWidget* parent)
        : QDialog(parent)
        , _modName(modName)
    {
        setWindowTitle(tr("Edit AI Packet"));
        setModal(true);
        resize(660, 620);

        auto* layout = new QVBoxLayout(this);
        auto* form = new QFormLayout();
        _name = new QLineEdit(qString(definition.name), this);
        _name->setObjectName(QStringLiteral("fissionAiPacketSectionName"));
        form->addRow(tr("Packet name:"), _name);
        _packetNumber = new QLabel(this);
        form->addRow(tr("FISSION packet number:"), _packetNumber);
        layout->addLayout(form);

        auto* hint = new QLabel(
            tr("The table contains the packet's full FISSION settings. Required engine fields are retained from the selected template; you can edit values or add extra fields."), this);
        hint->setWordWrap(true);
        layout->addWidget(hint);

        _fields = new QTableWidget(this);
        _fields->setObjectName(QStringLiteral("fissionAiPacketFields"));
        _fields->setColumnCount(2);
        _fields->setHorizontalHeaderLabels({ tr("Setting"), tr("Value") });
        _fields->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
        _fields->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
        _fields->setSelectionBehavior(QAbstractItemView::SelectRows);
        _fields->setSelectionMode(QAbstractItemView::SingleSelection);
        _fields->setAlternatingRowColors(true);
        layout->addWidget(_fields, 1);

        auto* fieldActions = new QHBoxLayout();
        auto* addField = new QPushButton(tr("Add Setting"), this);
        addField->setObjectName(QStringLiteral("addFissionAiPacketFieldButton"));
        connect(addField, &QPushButton::clicked, this, [this] {
            const int row = _fields->rowCount();
            _fields->insertRow(row);
            _fields->setItem(row, 0, new QTableWidgetItem(QStringLiteral("new_field")));
            _fields->setItem(row, 1, new QTableWidgetItem(QString{}));
            _fields->setCurrentCell(row, 0);
            _fields->editItem(_fields->item(row, 0));
        });
        fieldActions->addWidget(addField);

        auto* removeField = new QPushButton(tr("Remove Setting"), this);
        removeField->setObjectName(QStringLiteral("removeFissionAiPacketFieldButton"));
        connect(removeField, &QPushButton::clicked, this, [this] {
            const int row = _fields->currentRow();
            if (row >= 0) {
                _fields->removeRow(row);
            }
        });
        fieldActions->addWidget(removeField);
        fieldActions->addStretch();
        layout->addLayout(fieldActions);

        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, this);
        connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
        connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
        layout->addWidget(buttons);

        for (const auto& [key, value] : definition.fields) {
            const int row = _fields->rowCount();
            _fields->insertRow(row);
            _fields->setItem(row, 0, new QTableWidgetItem(qString(key)));
            _fields->setItem(row, 1, new QTableWidgetItem(qString(value)));
        }
        connect(_name, &QLineEdit::textChanged, this, [this] { updatePacketNumber(); });
        updatePacketNumber();
    }

    [[nodiscard]] project::FissionAiPacketDefinition definition() const
    {
        project::FissionAiPacketDefinition result;
        result.name = utf8String(_name->text().trimmed());
        for (int row = 0; row < _fields->rowCount(); ++row) {
            const QTableWidgetItem* keyItem = _fields->item(row, 0);
            const QTableWidgetItem* valueItem = _fields->item(row, 1);
            if (keyItem == nullptr || valueItem == nullptr) {
                continue;
            }
            const std::string key = utf8String(keyItem->text().trimmed().toLower());
            if (!key.empty()) {
                result.fields[key] = utf8String(valueItem->text());
            }
        }
        result.fields.erase("packet_num");
        return result;
    }

private:
    void updatePacketNumber()
    {
        const int number = project::fissionAiPacketNumber(_modName, utf8String(_name->text().trimmed()));
        _packetNumber->setText(number < 0 ? tr("Not assigned") : QString::number(number));
    }

    std::string _modName;
    QLineEdit* _name = nullptr;
    QLabel* _packetNumber = nullptr;
    QTableWidget* _fields = nullptr;
};

} // namespace

FissionAiPacketProjectDialog::FissionAiPacketProjectDialog(
    const project::Project& project,
    resource::GameResources& resources,
    QWidget* parent)
    : QDialog(parent)
    , _project(project)
    , _resources(resources)
{
    setWindowTitle(tr("Combat AI Packets in This Mod"));
    setModal(true);
    resize(700, 480);

    auto* layout = new QVBoxLayout(this);
    auto* intro = new QLabel(
        tr("Create custom combat behaviour by copying an existing AI packet and changing its settings. MUCK assigns FISSION's packet number from the mod and packet name."), this);
    intro->setWordWrap(true);
    layout->addWidget(intro);

    _packetTree = new QTreeWidget(this);
    _packetTree->setObjectName(QStringLiteral("fissionAiPacketTree"));
    _packetTree->setColumnCount(3);
    _packetTree->setHeaderLabels({ tr("Packet"), tr("Runtime number"), tr("Settings") });
    _packetTree->setRootIsDecorated(false);
    _packetTree->setAlternatingRowColors(true);
    _packetTree->setSelectionMode(QAbstractItemView::SingleSelection);
    _packetTree->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    _packetTree->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    _packetTree->header()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    connect(_packetTree, &QTreeWidget::itemSelectionChanged, this, [this] {
        const bool selected = selectedPacketIndex() >= 0;
        _editButton->setEnabled(selected);
        _removeButton->setEnabled(selected);
    });
    connect(_packetTree, &QTreeWidget::itemDoubleClicked, this, [this] { editSelectedPacket(); });
    layout->addWidget(_packetTree, 1);

    auto* actions = new QHBoxLayout();
    auto* newButton = new QPushButton(tr("New Packet..."), this);
    newButton->setObjectName(QStringLiteral("newFissionAiPacketButton"));
    connect(newButton, &QPushButton::clicked, this, [this] { createPacket(); });
    actions->addWidget(newButton);

    _editButton = new QPushButton(tr("Edit..."), this);
    _editButton->setObjectName(QStringLiteral("editFissionAiPacketButton"));
    _editButton->setEnabled(false);
    connect(_editButton, &QPushButton::clicked, this, [this] { editSelectedPacket(); });
    actions->addWidget(_editButton);

    _removeButton = new QPushButton(tr("Remove"), this);
    _removeButton->setObjectName(QStringLiteral("removeFissionAiPacketButton"));
    _removeButton->setEnabled(false);
    connect(_removeButton, &QPushButton::clicked, this, [this] { removeSelectedPacket(); });
    actions->addWidget(_removeButton);
    actions->addStretch();
    layout->addLayout(actions);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttons);

    std::string error;
    const auto loaded = project::FissionAiProjectStore::load(_project, &error);
    if (!loaded) {
        QtDialogs::showError(this, tr("Could Not Load AI Packets"), qString(error));
    } else {
        _aiProject = *loaded;
        _loaded = true;
    }
    refreshPacketList();
}

void FissionAiPacketProjectDialog::refreshPacketList(int selectedIndex)
{
    _packetTree->clear();
    for (std::size_t index = 0; index < _aiProject.packets.size(); ++index) {
        const auto& packet = _aiProject.packets[index];
        auto* item = new QTreeWidgetItem(_packetTree);
        item->setText(0, qString(packet.name));
        item->setText(1, QString::number(project::fissionAiPacketNumber(_project.descriptor().internalName, packet.name)));
        item->setText(2, QString::number(static_cast<qulonglong>(packet.fields.size())));
        item->setToolTip(2, tr("Complete packet settings, including animation and display fields."));
        item->setData(0, Qt::UserRole, static_cast<qulonglong>(index));
        if (static_cast<int>(index) == selectedIndex) {
            _packetTree->setCurrentItem(item);
        }
    }
    const bool selected = selectedPacketIndex() >= 0;
    _editButton->setEnabled(_loaded && selected);
    _removeButton->setEnabled(_loaded && selected);
}

int FissionAiPacketProjectDialog::selectedPacketIndex() const
{
    const QTreeWidgetItem* item = _packetTree->currentItem();
    if (item == nullptr) {
        return -1;
    }
    const qulonglong index = item->data(0, Qt::UserRole).toULongLong();
    if (index >= _aiProject.packets.size()) {
        return -1;
    }
    return static_cast<int>(index);
}

bool FissionAiPacketProjectDialog::saveProjectData(project::FissionAiProject updated)
{
    const auto issues = project::validateFissionAiProject(_project.descriptor(), updated);
    if (!issues.empty()) {
        QtDialogs::showError(this, tr("AI Packet Is Invalid"), qString(issues.front().message));
        return false;
    }

    const std::vector<fission::FissionAiPacketEntry> activePackets = _resources.fissionAiPackets();
    for (const auto& definition : updated.packets) {
        const int number = project::fissionAiPacketNumber(_project.descriptor().internalName, definition.name);
        for (const auto& active : activePackets) {
            const bool sameProjectPacket = !active.vanilla
                && lowerAscii(active.modName) == lowerAscii(_project.descriptor().internalName)
                && lowerAscii(active.packet.name) == lowerAscii(definition.name);
            if (active.packet.packetNum == number && !sameProjectPacket) {
                QtDialogs::showError(this, tr("AI Packet Number Collision"),
                    tr("'%1' would use packet number %2, which is already used by '%3' from '%4'. Choose a different packet name.")
                        .arg(qString(definition.name)).arg(number)
                        .arg(qString(active.packet.name), packetSourceLabel(active)));
                return false;
            }
        }
    }

    std::string error;
    if (!project::FissionAiProjectStore::save(_project, updated, &error)) {
        QtDialogs::showError(this, tr("Could Not Save AI Packets"), qString(error));
        return false;
    }

    _aiProject = std::move(updated);
    _resources.files().refresh();
    _resources.clearCaches();
    _changed = true;
    return true;
}

void FissionAiPacketProjectDialog::createPacket()
{
    if (!_loaded) {
        return;
    }
    std::vector<fission::FissionAiPacketEntry> templates = _resources.fissionAiPackets();
    templates.erase(std::remove_if(templates.begin(), templates.end(), [](const auto& entry) {
        return entry.fields.empty();
    }), templates.end());
    std::sort(templates.begin(), templates.end(), [](const auto& left, const auto& right) {
        if (left.packet.name != right.packet.name) {
            return left.packet.name < right.packet.name;
        }
        if (left.modName != right.modName) {
            return left.modName < right.modName;
        }
        return left.packet.packetNum < right.packet.packetNum;
    });
    if (templates.empty()) {
        QtDialogs::showError(this, tr("No AI Templates Available"),
            tr("MUCK could not find a complete AI packet in the active target or dependencies to use as a starting point."));
        return;
    }

    NewAiPacketDialog newDialog(templates, this);
    if (newDialog.exec() != QDialog::Accepted) {
        return;
    }
    const project::FissionAiPacketDefinition initial = newDialog.definition();
    EditAiPacketDialog editor(initial, _project.descriptor().internalName, this);
    if (editor.exec() != QDialog::Accepted) {
        return;
    }

    project::FissionAiProject updated = _aiProject;
    updated.packets.push_back(editor.definition());
    if (saveProjectData(std::move(updated))) {
        refreshPacketList(static_cast<int>(_aiProject.packets.size()) - 1);
    }
}

void FissionAiPacketProjectDialog::editSelectedPacket()
{
    const int index = selectedPacketIndex();
    if (!_loaded || index < 0) {
        return;
    }
    EditAiPacketDialog editor(
        _aiProject.packets[static_cast<std::size_t>(index)],
        _project.descriptor().internalName,
        this);
    if (editor.exec() != QDialog::Accepted) {
        return;
    }

    const project::FissionAiPacketDefinition& original = _aiProject.packets[static_cast<std::size_t>(index)];
    const project::FissionAiPacketDefinition edited = editor.definition();
    const int originalNumber = project::fissionAiPacketNumber(_project.descriptor().internalName, original.name);
    const int editedNumber = project::fissionAiPacketNumber(_project.descriptor().internalName, edited.name);
    if (originalNumber != editedNumber) {
        const ProjectPacketUse use = findProjectPacketUse(_project, originalNumber);
        if (!use.error.empty()) {
            QtDialogs::showError(this, tr("Could Not Check Packet Usage"), qString(use.error));
            return;
        }
        if (use.used) {
            QtDialogs::showError(this, tr("AI Packet Is Assigned"),
                tr("This packet is assigned to project critter '%1'. Change that critter's AI packet before renaming this packet.")
                    .arg(qString(use.prototypeName)));
            return;
        }
    }

    project::FissionAiProject updated = _aiProject;
    updated.packets[static_cast<std::size_t>(index)] = edited;
    if (saveProjectData(std::move(updated))) {
        refreshPacketList(index);
    }
}

void FissionAiPacketProjectDialog::removeSelectedPacket()
{
    const int index = selectedPacketIndex();
    if (!_loaded || index < 0) {
        return;
    }

    const auto& packet = _aiProject.packets[static_cast<std::size_t>(index)];
    const int packetNumber = project::fissionAiPacketNumber(_project.descriptor().internalName, packet.name);
    const ProjectPacketUse use = findProjectPacketUse(_project, packetNumber);
    if (!use.error.empty()) {
        QtDialogs::showError(this, tr("Could Not Check Packet Usage"), qString(use.error));
        return;
    }
    if (use.used) {
        QtDialogs::showError(this, tr("AI Packet Is In Use"),
            tr("'%1' is assigned to project critter '%2'. Change that critter's AI packet before removing the packet.")
                .arg(qString(packet.name), qString(use.prototypeName)));
        return;
    }

    project::FissionAiProject updated = _aiProject;
    updated.packets.erase(updated.packets.begin() + index);
    if (saveProjectData(std::move(updated))) {
        refreshPacketList(std::min(index, static_cast<int>(_aiProject.packets.size()) - 1));
    }
}

} // namespace geck
