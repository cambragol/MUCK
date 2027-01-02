#pragma once

#include <optional>
#include <string>
#include <vector>

#include <QDialog>

#include "project/FissionScriptProject.h"
#include "project/Project.h"

QT_BEGIN_NAMESPACE
class QPushButton;
class QTreeWidget;
QT_END_NAMESPACE

namespace geck {

/// Manages the scripts registered by one FISSION mod project.
/// Script source files are retained when a registration is removed.
class FissionScriptProjectDialog final : public QDialog {
    Q_OBJECT

public:
    FissionScriptProjectDialog(
        const project::Project& project,
        project::FissionScriptProject scriptProject,
        std::optional<int> vanillaScriptCount = std::nullopt,
        QWidget* parent = nullptr);

    [[nodiscard]] bool changed() const noexcept { return _changed; }
    [[nodiscard]] std::optional<project::FissionScriptProject> takeUpdatedProject();

signals:
    void compiledOutputsChanged();

private slots:
    void createScript();
    void editSelectedScript();
    void editSelectedSource();
    void compileAllScripts();
    void removeSelectedScript();
    void updateSelection();
    void acceptChanges();

private:
    void setupUi();
    void refreshScriptList(int selectedIndex = -1);
    [[nodiscard]] int selectedScriptIndex() const;

    const project::Project& _project;
    project::FissionScriptProject _workingCopy;
    std::optional<int> _vanillaScriptCount;
    std::vector<std::string> _pendingSourceNames;
    std::optional<project::FissionScriptProject> _updatedProject;
    QTreeWidget* _scriptTree = nullptr;
    QPushButton* _editButton = nullptr;
    QPushButton* _editSourceButton = nullptr;
    QPushButton* _compileAllButton = nullptr;
    QPushButton* _removeButton = nullptr;
    bool _changed = false;
};

} // namespace geck
