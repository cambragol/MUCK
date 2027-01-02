#pragma once

#include <QDialog>

#include <optional>

#include "project/ProjectDescriptor.h"
#include "project/ProjectWorkspace.h"
#include "project/TargetInstallation.h"
#include "ui/widgets/ProjectDependenciesEditor.h"

QT_BEGIN_NAMESPACE
class QLineEdit;
class QPlainTextEdit;
class QLabel;
QT_END_NAMESPACE

namespace geck {

class ProjectPropertiesDialog final : public QDialog {
    Q_OBJECT

public:
    explicit ProjectPropertiesDialog(const project::ProjectDescriptor& descriptor, QWidget* parent = nullptr);
    ProjectPropertiesDialog(const project::ProjectDescriptor& descriptor,
        const project::ProjectWorkspace& workspace, QWidget* parent = nullptr);

    [[nodiscard]] std::optional<project::ProjectDescriptor> takeUpdatedDescriptor();
    [[nodiscard]] std::optional<project::TargetInstallation> takeUpdatedTargetInstallation();

private:
    ProjectPropertiesDialog(const project::ProjectDescriptor& descriptor,
        std::optional<project::ProjectWorkspace> workspace, QWidget* parent);
    void acceptChanges();
    void chooseTargetInstallation();
    void updateTargetInstallationLabel();

    project::ProjectDescriptor _originalDescriptor;
    std::optional<project::ProjectDescriptor> _updatedDescriptor;
    std::optional<project::ProjectWorkspace> _workspace;
    std::optional<project::TargetInstallation> _currentInstallation;
    std::optional<project::TargetInstallation> _updatedInstallation;
    QLabel* _targetInstallationLabel = nullptr;
    QLineEdit* _displayNameEdit = nullptr;
    QLineEdit* _internalNameEdit = nullptr;
    QLineEdit* _authorEdit = nullptr;
    QLineEdit* _versionEdit = nullptr;
    QPlainTextEdit* _descriptionEdit = nullptr;
    ProjectDependenciesEditor* _dependenciesEditor = nullptr;
};

} // namespace geck
