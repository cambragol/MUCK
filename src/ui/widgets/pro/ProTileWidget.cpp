#include "ProTileWidget.h"
#include <QFormLayout>
#include <QGroupBox>

#include <algorithm>
#include <limits>

namespace geck {

ProTileWidget::ProTileWidget(resource::GameResources& resources, QWidget* parent)
    : ProTabWidget(resources, parent)
    , _materialIdCombo(nullptr) {
    setupUI();
}

void ProTileWidget::setupUI() {
    QGroupBox* tileGroup = createStandardGroupBox("Tile Properties");
    QFormLayout* tileLayout = createStandardFormLayout();

    _materialIdCombo = createMaterialComboBox("Material type for this tile");
    tileLayout->addRow("Material:", _materialIdCombo);

    _scriptIdEdit = createSpinBox(0, std::numeric_limits<int>::max(),
        "Script used by this tile in a FISSION mod");
    _scriptIdEdit->setObjectName(QStringLiteral("fissionTileScriptId"));
    _scriptIdLabel = new QLabel(tr("Script ID:"), this);
    tileLayout->addRow(_scriptIdLabel, _scriptIdEdit);
    _scriptIdEdit->setVisible(false);
    _scriptIdLabel->setVisible(false);

    addLayoutToGroupBox(tileGroup, tileLayout);
    _mainLayout->addWidget(tileGroup);
    _mainLayout->addStretch();
}

void ProTileWidget::loadFromPro(const std::shared_ptr<Pro>& pro) {
    if (!pro || !canHandle(pro))
        return;

    _tileData = pro->tileData;
    setComboIndexSafe(_materialIdCombo, _tileData.materialId);
    if (_scriptIdEdit) {
        _scriptIdEdit->setValue(static_cast<int>(std::min<uint32_t>(
            pro->header.flags, static_cast<uint32_t>(std::numeric_limits<int>::max()))));
    }
}

void ProTileWidget::saveToPro(std::shared_ptr<Pro>& pro) {
    if (!pro || !canHandle(pro))
        return;

    _tileData.materialId = static_cast<uint32_t>(getComboIndex(_materialIdCombo));
    pro->tileData = _tileData;
    if (_fissionProjectMode && _scriptIdEdit) {
        pro->header.flags = static_cast<uint32_t>(_scriptIdEdit->value());
    }
}

void ProTileWidget::setFissionProjectMode(bool enabled)
{
    _fissionProjectMode = enabled;
    if (_scriptIdEdit) {
        _scriptIdEdit->setVisible(enabled);
    }
    if (_scriptIdLabel) {
        _scriptIdLabel->setVisible(enabled);
    }
}

bool ProTileWidget::canHandle(const std::shared_ptr<Pro>& pro) const {
    return pro && pro->type() == Pro::OBJECT_TYPE::TILE;
}

QString ProTileWidget::getTabLabel() const {
    return "Tile";
}

} // namespace geck
