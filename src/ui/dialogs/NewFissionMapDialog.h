#pragma once

#include <cstddef>
#include <optional>

#include <QDialog>

#include "project/FissionMapProject.h"

QT_BEGIN_NAMESPACE
class QCheckBox;
class QComboBox;
class QLineEdit;
class QSpinBox;
QT_END_NAMESPACE

namespace geck {

struct NewFissionMapRequest {
    project::FissionMapDefinition map;
    std::optional<project::FissionWorldmapArea> newArea;
    std::optional<std::size_t> existingAreaIndex;
    std::optional<project::FissionMapEntrance> entrance;
};

/// Collects the FISSION registry information needed to create a project-owned map.
class NewFissionMapDialog final : public QDialog {
    Q_OBJECT

public:
    NewFissionMapDialog(
        const project::ProjectDescriptor& descriptor,
        const project::FissionMapProject& existing,
        QWidget* parent = nullptr);

    [[nodiscard]] std::optional<NewFissionMapRequest> takeRequest();

private:
    void updateAreaControls();
    void acceptChanges();

    project::ProjectDescriptor _descriptor;
    project::FissionMapProject _existing;
    std::optional<NewFissionMapRequest> _request;

    QLineEdit* _mapNameEdit = nullptr;
    QLineEdit* _lookupNameEdit = nullptr;
    QLineEdit* _musicEdit = nullptr;
    QLineEdit* _elevationNameEdits[3] = { nullptr, nullptr, nullptr };
    QCheckBox* _savedCheck = nullptr;
    QCheckBox* _automapCheck = nullptr;

    QComboBox* _areaModeCombo = nullptr;
    QComboBox* _existingAreaCombo = nullptr;
    QLineEdit* _areaNameEdit = nullptr;
    QLineEdit* _areaDisplayNameEdit = nullptr;
    QSpinBox* _worldXSpin = nullptr;
    QSpinBox* _worldYSpin = nullptr;
    QComboBox* _areaSizeCombo = nullptr;
    QCheckBox* _startOnCheck = nullptr;
    QCheckBox* _lockedCheck = nullptr;

    QLineEdit* _entranceLabelEdit = nullptr;
    QSpinBox* _townXSpin = nullptr;
    QSpinBox* _townYSpin = nullptr;
    QComboBox* _entranceElevationCombo = nullptr;
    QSpinBox* _entranceTileSpin = nullptr;
    QComboBox* _entranceRotationCombo = nullptr;
};

} // namespace geck
