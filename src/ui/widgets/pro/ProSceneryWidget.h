#pragma once

#include "ProTabWidget.h"

class QGroupBox;
class QLineEdit;

namespace geck {

class ProSceneryWidget : public ProTabWidget {
    Q_OBJECT

public:
    explicit ProSceneryWidget(resource::GameResources& resources, QWidget* parent = nullptr);
    ~ProSceneryWidget() override = default;

    void loadFromPro(const std::shared_ptr<Pro>& pro) override;
    void saveToPro(std::shared_ptr<Pro>& pro) override;
    bool canHandle(const std::shared_ptr<Pro>& pro) const override;
    QString getTabLabel() const override;

    bool hasValidFlags() const;

private:
    void setupUI();
    void updateTypeSpecificGroups();
    void onSceneryTypeChanged();
    int currentSceneryTypeValue() const;
    Pro::SCENERY_TYPE currentSceneryType() const;

    QComboBox* _materialIdCombo;
    QSpinBox* _soundIdEdit;
    QComboBox* _typeCombo;
    QSpinBox* _scriptSidEdit;
    QLineEdit* _extendedFlagsEdit;

    QGroupBox* _doorGroup;
    QGroupBox* _stairsGroup;
    QGroupBox* _elevatorGroup;
    QGroupBox* _ladderGroup;
    QGroupBox* _genericGroup;

    QSpinBox* _doorOpenFlagsEdit;
    QSpinBox* _doorKeyCodeEdit;
    QSpinBox* _stairsDestBuiltTileEdit;
    QSpinBox* _stairsDestinationMapEdit;
    QSpinBox* _elevatorTypeEdit;
    QSpinBox* _elevatorLevelEdit;
    QSpinBox* _ladderDestBuiltTileEdit;
    QLineEdit* _genericFlagsEdit;

    bool _loading;
    uint32_t _loadedSubtypeId;
    uint32_t _loadedMaterialId;
};

} // namespace geck
