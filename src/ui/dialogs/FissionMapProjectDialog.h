#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include <QDialog>

#include "project/FissionMapProject.h"

QT_BEGIN_NAMESPACE
class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QSpinBox;
class QStackedWidget;
class QTreeWidget;
class QTreeWidgetItem;
QT_END_NAMESPACE

namespace geck {

/// Browses and edits the maps and world-map settings owned by a project.
class FissionMapProjectDialog final : public QDialog {
    Q_OBJECT

public:
    FissionMapProjectDialog(
        const project::ProjectDescriptor& descriptor,
        const project::FissionMapProject& mapProject,
        const std::filesystem::path& workspaceRoot,
        QWidget* parent = nullptr);

    [[nodiscard]] std::optional<project::FissionMapProject> takeUpdatedProject();

private:
    enum class ItemKind {
        Overview = -1,
        Map = 0,
        Area = 1,
        Entrance = 2,
        AvailableMap = 3,
    };

    void populateTree(ItemKind selectKind = ItemKind::Overview, int primaryIndex = -1, int secondaryIndex = -1);
    void handleCurrentItemChanged(QTreeWidgetItem* current, QTreeWidgetItem* previous);
    void showCurrentItem(QTreeWidgetItem* item);
    void commitCurrentPage();
    void updateEntranceButtons();
    void refreshAvailableMaps();
    void useSelectedMap();
    void addArea();
    void addEntrance();
    void removeEntrance();
    void acceptChanges();

    project::ProjectDescriptor _descriptor;
    project::FissionMapProject _workingCopy;
    std::filesystem::path _workspaceRoot;
    std::optional<project::FissionMapProject> _updatedProject;

    QTreeWidget* _tree = nullptr;
    QStackedWidget* _pages = nullptr;
    QPushButton* _useMapButton = nullptr;
    QLabel* _availableMapNameLabel = nullptr;
    QLabel* _availableMapInfoLabel = nullptr;
    std::vector<std::string> _availableMapNames;
    QPushButton* _addAreaButton = nullptr;
    QPushButton* _addEntranceButton = nullptr;
    QPushButton* _removeEntranceButton = nullptr;
    QLabel* _overviewLabel = nullptr;

    ItemKind _currentKind = ItemKind::Overview;
    int _currentIndex = -1;
    int _currentSubIndex = -1;

    QLineEdit* _mapLookupNameEdit = nullptr;
    QLineEdit* _mapFileNameEdit = nullptr;
    QCheckBox* _mapSavedCheck = nullptr;
    QCheckBox* _mapAutomapCheck = nullptr;
    QLineEdit* _mapMusicEdit = nullptr;
    QLineEdit* _mapElevationNameEdits[3] = { nullptr, nullptr, nullptr };

    QLineEdit* _areaNameEdit = nullptr;
    QLineEdit* _areaDisplayNameEdit = nullptr;
    QSpinBox* _areaWorldXSpin = nullptr;
    QSpinBox* _areaWorldYSpin = nullptr;
    QComboBox* _areaSizeCombo = nullptr;
    QCheckBox* _areaStartOnCheck = nullptr;
    QCheckBox* _areaLockedCheck = nullptr;
    QLabel* _areaTownMapArtIndexLabel = nullptr;
    QLabel* _areaTownMapLabelArtIndexLabel = nullptr;

    QComboBox* _entranceMapCombo = nullptr;
    QCheckBox* _entranceEnabledCheck = nullptr;
    QLineEdit* _entranceLabelEdit = nullptr;
    QSpinBox* _entranceTownXSpin = nullptr;
    QSpinBox* _entranceTownYSpin = nullptr;
    QComboBox* _entranceElevationCombo = nullptr;
    QSpinBox* _entranceTileSpin = nullptr;
    QComboBox* _entranceRotationCombo = nullptr;
};

} // namespace geck
