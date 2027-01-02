#pragma once

#include <QDialog>

#include <optional>

#include "project/Project.h"
#include "project/TargetInstallation.h"
#include "ui/widgets/ProjectDependenciesEditor.h"

QT_BEGIN_NAMESPACE
class QComboBox;
class QLineEdit;
class QPlainTextEdit;
class QLabel;
class QPushButton;
QT_END_NAMESPACE

namespace geck {

class NewProjectDialog final : public QDialog {
    Q_OBJECT

public:
    explicit NewProjectDialog(QWidget* parent = nullptr);

    [[nodiscard]] std::optional<project::Project> takeCreatedProject();

private:
    void updateSuggestedInternalName(const QString& displayName);
    void updateSuggestedWorkspace();
    void updateTargetDescription();
    void browseWorkspaceParent();
    void chooseTargetInstallation();
    void updateTargetInstallationLabel();
    void createProject();

    QLineEdit* _displayNameEdit = nullptr;
    QLineEdit* _internalNameEdit = nullptr;
    QLineEdit* _authorEdit = nullptr;
    QLineEdit* _versionEdit = nullptr;
    QPlainTextEdit* _descriptionEdit = nullptr;
    QComboBox* _targetCombo = nullptr;
    QLabel* _targetDescription = nullptr;
    QLabel* _targetInstallationLabel = nullptr;
    QPushButton* _targetInstallationButton = nullptr;
    QPushButton* _createButton = nullptr;
    QWidget* _dependenciesContainer = nullptr;
    ProjectDependenciesEditor* _dependenciesEditor = nullptr;
    QLineEdit* _workspaceEdit = nullptr;
    bool _internalNameEdited = false;
    bool _workspaceEdited = false;
    std::optional<project::TargetInstallation> _targetInstallation;
    std::optional<project::Project> _createdProject;
};

} // namespace geck
