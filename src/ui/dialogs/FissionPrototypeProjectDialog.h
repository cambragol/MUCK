#pragma once

#include <QDialog>

#include "project/FissionProtoProject.h"
#include "project/Project.h"

class QTreeWidget;
class QPushButton;

namespace geck {

namespace resource {
class GameResources;
}

/// Project-facing manager for objects authored by a FISSION mod.
/// Runtime list files, message offsets and hashed PIDs are generated internally.
class FissionPrototypeProjectDialog final : public QDialog {
    Q_OBJECT

public:
    FissionPrototypeProjectDialog(
        const project::Project& project,
        project::FissionProtoProject protoProject,
        resource::GameResources& resources,
        QWidget* parent = nullptr);

    [[nodiscard]] bool changed() const noexcept { return _changed; }

private slots:
    void createObject();
    void editSelectedProperties();
    void editSelectedText();
    void assignScriptToSelectedObject();
    void clearScriptFromSelectedObject();
    void manageAiPackets();
    void assignAiPacketToSelectedObject();
    void clearAiPacketFromSelectedObject();
    void updateSelection();

private:
    void setupUi();
    void refreshObjectList(int selectedIndex = -1);
    [[nodiscard]] int selectedObjectIndex() const;
    [[nodiscard]] bool saveProjectData(project::FissionProtoProject updated);
    [[nodiscard]] bool migrateLegacyProjectProperties();

    const project::Project& _project;
    project::FissionProtoProject _protoProject;
    resource::GameResources& _resources;
    QTreeWidget* _objectTree = nullptr;
    QPushButton* _editPropertiesButton = nullptr;
    QPushButton* _editTextButton = nullptr;
    QPushButton* _assignScriptButton = nullptr;
    QPushButton* _clearScriptButton = nullptr;
    QPushButton* _manageAiPacketsButton = nullptr;
    QPushButton* _assignAiPacketButton = nullptr;
    QPushButton* _clearAiPacketButton = nullptr;
    bool _changed = false;
};

} // namespace geck
