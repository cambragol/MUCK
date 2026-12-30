#pragma once

#include <QDialog>

#include <optional>

#include "project/ProjectDescriptor.h"
#include "ui/widgets/ProjectDependenciesEditor.h"

QT_BEGIN_NAMESPACE
class QLineEdit;
class QPlainTextEdit;
QT_END_NAMESPACE

namespace geck {

class ProjectPropertiesDialog final : public QDialog {
    Q_OBJECT

public:
    explicit ProjectPropertiesDialog(const project::ProjectDescriptor& descriptor, QWidget* parent = nullptr);

    [[nodiscard]] std::optional<project::ProjectDescriptor> takeUpdatedDescriptor();

private:
    void acceptChanges();

    project::ProjectDescriptor _originalDescriptor;
    std::optional<project::ProjectDescriptor> _updatedDescriptor;
    QLineEdit* _displayNameEdit = nullptr;
    QLineEdit* _internalNameEdit = nullptr;
    QLineEdit* _authorEdit = nullptr;
    QLineEdit* _versionEdit = nullptr;
    QPlainTextEdit* _descriptionEdit = nullptr;
    ProjectDependenciesEditor* _dependenciesEditor = nullptr;
};

} // namespace geck
