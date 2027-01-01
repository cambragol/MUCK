#pragma once

#include <QDialog>

#include "project/FissionAiProject.h"
#include "project/Project.h"

class QTreeWidget;
class QPushButton;

namespace geck {

namespace resource {
class GameResources;
}

/// Manages combat-AI packets owned by one FISSION project.
class FissionAiPacketProjectDialog final : public QDialog {
public:
    FissionAiPacketProjectDialog(
        const project::Project& project,
        resource::GameResources& resources,
        QWidget* parent = nullptr);

    [[nodiscard]] bool changed() const noexcept { return _changed; }

private:
    void refreshPacketList(int selectedIndex = -1);
    [[nodiscard]] int selectedPacketIndex() const;
    void createPacket();
    void editSelectedPacket();
    void removeSelectedPacket();
    [[nodiscard]] bool saveProjectData(project::FissionAiProject updated);

    const project::Project& _project;
    resource::GameResources& _resources;
    project::FissionAiProject _aiProject;
    QTreeWidget* _packetTree = nullptr;
    QPushButton* _editButton = nullptr;
    QPushButton* _removeButton = nullptr;
    bool _changed = false;
    bool _loaded = false;
};

} // namespace geck
