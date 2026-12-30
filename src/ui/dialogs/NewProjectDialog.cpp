#include "NewProjectDialog.h"
#include "util/Utf8Path.h"

#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QStandardPaths>
#include <QVBoxLayout>

#include <filesystem>
#include <exception>
#include <utility>
#include <string>
#include <string_view>

namespace geck {
namespace {

QString internalNameFromDisplayName(const QString& displayName)
{
    QString result;
    result.reserve(displayName.size());
    bool previousUnderscore = false;
    for (QChar character : displayName) {
        const ushort value = character.unicode();
        const bool allowed = (value >= 'a' && value <= 'z')
            || (value >= 'A' && value <= 'Z')
            || (value >= '0' && value <= '9');
        if (allowed) {
            result.append(character);
            previousUnderscore = false;
        } else if (!result.isEmpty() && !previousUnderscore) {
            result.append('_');
            previousUnderscore = true;
        }
    }
    while (result.endsWith('_')) {
        result.chop(1);
    }
    if (result.size() > static_cast<qsizetype>(project::kMaximumInternalNameLength)) {
        result.truncate(static_cast<qsizetype>(project::kMaximumInternalNameLength));
    }
    return result;
}

std::filesystem::path pathFromQString(const QString& value)
{
    const QByteArray utf8 = value.toUtf8();
    return util::pathFromUtf8(
        std::string_view(utf8.constData(), static_cast<std::size_t>(utf8.size())));
}

} // namespace

NewProjectDialog::NewProjectDialog(QWidget* parent)
    : QDialog(parent)
{
    setWindowTitle(tr("Create New MUCK Project"));
    setModal(true);

    auto* layout = new QVBoxLayout(this);
    auto* form = new QFormLayout();
    form->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);

    _displayNameEdit = new QLineEdit(this);
    _displayNameEdit->setPlaceholderText(tr("My Fallout Mod"));
    form->addRow(tr("Project name:"), _displayNameEdit);

    _internalNameEdit = new QLineEdit(this);
    _internalNameEdit->setMaxLength(static_cast<int>(project::kMaximumInternalNameLength));
    _internalNameEdit->setToolTip(tr("Stable ASCII identifier used for generated IDs and package naming."));
    form->addRow(tr("Internal name:"), _internalNameEdit);

    _targetCombo = new QComboBox(this);
    for (const project::TargetProfile& profile : project::targetProfiles()) {
        _targetCombo->addItem(QString::fromUtf8(profile.displayName.data(), static_cast<qsizetype>(profile.displayName.size())),
            static_cast<int>(profile.id));
    }
    _targetCombo->setCurrentIndex(_targetCombo->findData(static_cast<int>(project::TargetProfileId::FissionFallout2)));
    form->addRow(tr("Target:"), _targetCombo);
    _targetDescription = new QLabel(this);
    _targetDescription->setWordWrap(true);
    form->addRow(QString(), _targetDescription);

    _dependenciesContainer = new QWidget(this);
    _dependenciesContainer->setObjectName(QStringLiteral("projectDependenciesSection"));
    auto* dependenciesLayout = new QVBoxLayout(_dependenciesContainer);
    dependenciesLayout->setContentsMargins(0, 0, 0, 0);
    auto* dependenciesLabel = new QLabel(
        tr("Other FISSION mods this project expects to be installed. Enter each mod's internal name. This is metadata only; FISSION does not automatically install or load them."), _dependenciesContainer);
    dependenciesLabel->setWordWrap(true);
    dependenciesLayout->addWidget(dependenciesLabel);
    _dependenciesEditor = new ProjectDependenciesEditor(_dependenciesContainer);
    dependenciesLayout->addWidget(_dependenciesEditor);
    form->addRow(tr("Dependencies:"), _dependenciesContainer);

    _authorEdit = new QLineEdit(this);
    form->addRow(tr("Author:"), _authorEdit);

    _versionEdit = new QLineEdit(QStringLiteral("0.1.0"), this);
    form->addRow(tr("Version:"), _versionEdit);

    _descriptionEdit = new QPlainTextEdit(this);
    _descriptionEdit->setPlaceholderText(tr("Optional project description"));
    _descriptionEdit->setMaximumHeight(90);
    form->addRow(tr("Description:"), _descriptionEdit);

    auto* workspaceRow = new QHBoxLayout();
    _workspaceEdit = new QLineEdit(this);
    auto* browseButton = new QPushButton(tr("Browse..."), this);
    workspaceRow->addWidget(_workspaceEdit, 1);
    workspaceRow->addWidget(browseButton);
    form->addRow(tr("Workspace folder:"), workspaceRow);

    auto* note = new QLabel(tr("MUCK will create a new folder at this location. Existing folders are not overwritten."), this);
    note->setWordWrap(true);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Cancel, this);
    auto* createButton = buttons->addButton(tr("Create"), QDialogButtonBox::AcceptRole);
    createButton->setDefault(true);

    layout->addLayout(form);
    layout->addWidget(note);
    layout->addWidget(buttons);

    connect(_displayNameEdit, &QLineEdit::textChanged, this, &NewProjectDialog::updateSuggestedInternalName);
    connect(_targetCombo, qOverload<int>(&QComboBox::currentIndexChanged), this, [this] { updateTargetDescription(); });
    connect(_internalNameEdit, &QLineEdit::textEdited, this, [this] {
        _internalNameEdited = true;
        _dependenciesEditor->setProjectInternalName(_internalNameEdit->text());
        if (!_workspaceEdited) {
            updateSuggestedWorkspace();
        }
    });
    connect(_workspaceEdit, &QLineEdit::textEdited, this, [this] { _workspaceEdited = true; });
    connect(browseButton, &QPushButton::clicked, this, &NewProjectDialog::browseWorkspaceParent);
    connect(buttons, &QDialogButtonBox::accepted, this, &NewProjectDialog::createProject);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    _displayNameEdit->setText(tr("My Fallout Mod"));
    _dependenciesEditor->setProjectInternalName(_internalNameEdit->text());
    updateTargetDescription();
    _displayNameEdit->setFocus();
    resize(560, sizeHint().height());
}

std::optional<project::Project> NewProjectDialog::takeCreatedProject()
{
    return std::move(_createdProject);
}

void NewProjectDialog::updateSuggestedInternalName(const QString& displayName)
{
    if (_internalNameEdited) {
        return;
    }
    _internalNameEdit->setText(internalNameFromDisplayName(displayName));
    _dependenciesEditor->setProjectInternalName(_internalNameEdit->text());
    if (!_workspaceEdited) {
        updateSuggestedWorkspace();
    }
}

void NewProjectDialog::updateSuggestedWorkspace()
{
    QString documents = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    if (documents.isEmpty()) {
        documents = QDir::homePath();
    }
    const QString internalName = _internalNameEdit->text().isEmpty()
        ? QStringLiteral("NewProject") : _internalNameEdit->text();
    _workspaceEdit->setText(QDir::cleanPath(documents + QStringLiteral("/MUCK Projects/") + internalName));
}

void NewProjectDialog::updateTargetDescription()
{
    const auto* profile = project::findTargetProfile(
        static_cast<project::TargetProfileId>(_targetCombo->currentData().toInt()));
    if (profile == nullptr) {
        _targetDescription->clear();
        return;
    }
    _targetDescription->setText(profile->supportsIndependentMods
        ? tr("Creates an independently loadable FISSION mod.")
        : tr("Creates a total-conversion package. It is not an independently loadable FISSION mod."));
    _dependenciesContainer->setVisible(profile->supportsIndependentMods);
}

void NewProjectDialog::browseWorkspaceParent()
{
    const QString currentPath = _workspaceEdit->text();
    const QString currentParent = QFileInfo(currentPath).absolutePath();
    const QString startDirectory = QDir(currentParent).exists() ? currentParent : QDir::homePath();
    const QString parent = QFileDialog::getExistingDirectory(this, tr("Choose Workspace Parent Folder"), startDirectory);
    if (parent.isEmpty()) {
        return;
    }
    const QString folderName = _internalNameEdit->text().isEmpty()
        ? QStringLiteral("NewProject") : _internalNameEdit->text();
    _workspaceEdit->setText(QDir(parent).filePath(folderName));
    _workspaceEdited = true;
}

void NewProjectDialog::createProject()
{
    project::ProjectDescriptor descriptor;
    descriptor.displayName = _displayNameEdit->text().toStdString();
    descriptor.internalName = _internalNameEdit->text().toStdString();
    descriptor.author = _authorEdit->text().toStdString();
    descriptor.description = _descriptionEdit->toPlainText().toStdString();
    descriptor.version = _versionEdit->text().toStdString();
    descriptor.target = static_cast<project::TargetProfileId>(_targetCombo->currentData().toInt());
    const project::TargetProfile* profile = project::findTargetProfile(descriptor.target);
    if (profile != nullptr && profile->supportsIndependentMods) {
        descriptor.dependencies = _dependenciesEditor->dependencies();
    }

    const std::filesystem::path workspacePath = pathFromQString(_workspaceEdit->text().trimmed());
    if (workspacePath.empty() || workspacePath.filename().empty()) {
        QMessageBox::warning(this, tr("Invalid Workspace Folder"), tr("Choose a valid workspace folder."));
        return;
    }

    try {
        project::Project created = project::Project::create(std::move(descriptor), workspacePath);
        std::string error;
        if (!created.createWorkspace(&error)) {
            QMessageBox::warning(this, tr("Could Not Create Project"), QString::fromStdString(error));
            return;
        }
        _createdProject = std::move(created);
        accept();
    } catch (const std::exception& exception) {
        QMessageBox::warning(this, tr("Invalid Project Details"), QString::fromUtf8(exception.what()));
    }
}

} // namespace geck
