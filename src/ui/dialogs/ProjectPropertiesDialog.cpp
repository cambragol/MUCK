#include "ProjectPropertiesDialog.h"
#include "TargetInstallationDialog.h"

#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QPlainTextEdit>
#include <QVBoxLayout>

#include <utility>

namespace geck {

ProjectPropertiesDialog::ProjectPropertiesDialog(
    const project::ProjectDescriptor& descriptor,
    QWidget* parent)
    : ProjectPropertiesDialog(descriptor, std::optional<project::ProjectWorkspace>{}, parent)
{
}

ProjectPropertiesDialog::ProjectPropertiesDialog(
    const project::ProjectDescriptor& descriptor,
    const project::ProjectWorkspace& workspace,
    QWidget* parent)
    : ProjectPropertiesDialog(descriptor, std::optional<project::ProjectWorkspace>{workspace}, parent)
{
}

ProjectPropertiesDialog::ProjectPropertiesDialog(
    const project::ProjectDescriptor& descriptor,
    std::optional<project::ProjectWorkspace> workspace,
    QWidget* parent)
    : QDialog(parent)
    , _originalDescriptor(descriptor)
    , _workspace(std::move(workspace))
{
    setWindowTitle(tr("Project Properties"));
    setModal(true);

    auto* layout = new QVBoxLayout(this);
    auto* form = new QFormLayout();
    form->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);

    _displayNameEdit = new QLineEdit(QString::fromStdString(descriptor.displayName), this);
    form->addRow(tr("Project name:"), _displayNameEdit);

    _internalNameEdit = new QLineEdit(QString::fromStdString(descriptor.internalName), this);
    _internalNameEdit->setMaxLength(static_cast<int>(project::kMaximumInternalNameLength));
    _internalNameEdit->setReadOnly(descriptor.internalNameLocked);
    if (descriptor.internalNameLocked) {
        _internalNameEdit->setToolTip(tr("This name is locked because generated IDs already depend on it."));
    }
    form->addRow(tr("Internal name:"), _internalNameEdit);

    _authorEdit = new QLineEdit(QString::fromStdString(descriptor.author), this);
    form->addRow(tr("Author:"), _authorEdit);

    _versionEdit = new QLineEdit(QString::fromStdString(descriptor.version), this);
    form->addRow(tr("Version:"), _versionEdit);

    const project::TargetProfile* profile = project::findTargetProfile(descriptor.target);
    const QString targetName = profile
        ? QString::fromUtf8(profile->displayName.data(), static_cast<qsizetype>(profile->displayName.size()))
        : tr("Unknown target");
    auto* targetLabel = new QLabel(targetName, this);
    form->addRow(tr("Target:"), targetLabel);

    auto* installationRow = new QHBoxLayout();
    _targetInstallationLabel = new QLabel(this);
    _targetInstallationLabel->setObjectName(QStringLiteral("projectTargetInstallationStatus"));
    _targetInstallationLabel->setWordWrap(true);
    installationRow->addWidget(_targetInstallationLabel, 1);
    auto* installationButton = new QPushButton(tr("Change Installation..."), this);
    installationButton->setObjectName(QStringLiteral("changeProjectTargetInstallationButton"));
    installationButton->setEnabled(_workspace.has_value() && profile != nullptr);
    connect(installationButton, &QPushButton::clicked, this, &ProjectPropertiesDialog::chooseTargetInstallation);
    installationRow->addWidget(installationButton);
    form->addRow(tr("Base game installation:"), installationRow);

    if (_workspace) {
        std::string installationError;
        _currentInstallation = project::TargetInstallationStore::load(*_workspace, &installationError);
    }
    updateTargetInstallationLabel();

    _descriptionEdit = new QPlainTextEdit(QString::fromStdString(descriptor.description), this);
    _descriptionEdit->setMaximumHeight(100);
    form->addRow(tr("Description:"), _descriptionEdit);

    _dependenciesEditor = new ProjectDependenciesEditor(this);
    _dependenciesEditor->setDependencies(descriptor.dependencies);
    _dependenciesEditor->setProjectInternalName(QString::fromStdString(descriptor.internalName));
    connect(_internalNameEdit, &QLineEdit::textChanged, this,
        [this](const QString& name) { _dependenciesEditor->setProjectInternalName(name); });
    const bool supportsDependencies = profile != nullptr && profile->supportsIndependentMods;
    _dependenciesEditor->setVisible(supportsDependencies);
    if (supportsDependencies) {
        auto* dependencyLayout = new QVBoxLayout();
        auto* dependencyNote = new QLabel(
            tr("Other FISSION mods this project expects to be installed. FISSION records these names in mod metadata; it does not install or load them automatically."),
            this);
        dependencyNote->setWordWrap(true);
        dependencyLayout->addWidget(dependencyNote);
        dependencyLayout->addWidget(_dependenciesEditor);
        form->addRow(tr("Dependencies:"), dependencyLayout);
    }

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Cancel, this);
    auto* saveButton = buttons->addButton(tr("Save"), QDialogButtonBox::AcceptRole);
    saveButton->setDefault(true);

    layout->addLayout(form);
    layout->addWidget(buttons);

    connect(buttons, &QDialogButtonBox::accepted, this, &ProjectPropertiesDialog::acceptChanges);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    resize(560, sizeHint().height());
}

std::optional<project::ProjectDescriptor> ProjectPropertiesDialog::takeUpdatedDescriptor()
{
    return std::move(_updatedDescriptor);
}

std::optional<project::TargetInstallation> ProjectPropertiesDialog::takeUpdatedTargetInstallation()
{
    return std::move(_updatedInstallation);
}

void ProjectPropertiesDialog::chooseTargetInstallation()
{
    TargetInstallationDialog dialog(_originalDescriptor.target,
        _updatedInstallation ? _updatedInstallation : _currentInstallation, this);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    _updatedInstallation = dialog.takeInstallation();
    updateTargetInstallationLabel();
}

void ProjectPropertiesDialog::updateTargetInstallationLabel()
{
    const auto& installation = _updatedInstallation ? _updatedInstallation : _currentInstallation;
    if (!installation) {
        _targetInstallationLabel->setText(tr("Not configured. The project must be relinked to its base game installation before use."));
        return;
    }
    const std::u8string utf8 = installation->rootPath.u8string();
    _targetInstallationLabel->setText(QString::fromUtf8(
        reinterpret_cast<const char*>(utf8.data()), static_cast<qsizetype>(utf8.size())));
}

void ProjectPropertiesDialog::acceptChanges()
{
    project::ProjectDescriptor updated = _originalDescriptor;
    updated.displayName = _displayNameEdit->text().toStdString();
    updated.internalName = _internalNameEdit->text().toStdString();
    updated.author = _authorEdit->text().toStdString();
    updated.version = _versionEdit->text().toStdString();
    updated.description = _descriptionEdit->toPlainText().toStdString();
    updated.dependencies = _dependenciesEditor->dependencies();

    const std::vector<project::DescriptorIssue> issues = project::validateProjectDescriptor(updated);
    if (!issues.empty()) {
        QMessageBox::warning(this, tr("Invalid Project Properties"),
            QString::fromStdString(issues.front().field + ": " + issues.front().message));
        return;
    }

    _updatedDescriptor = std::move(updated);
    accept();
}

} // namespace geck
