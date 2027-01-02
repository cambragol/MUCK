#include "ProContainerKeyWidget.h"
#include "ui/theme/ThemeManager.h"
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QVBoxLayout>
#include <climits>

namespace geck {

ProContainerKeyWidget::ProContainerKeyWidget(resource::GameResources& resources, QWidget* parent)
    : ProTabWidget(resources, parent)
    , _containerMaxSizeEdit(nullptr)
    , _groundMagicHandsCheck(nullptr)
    , _keyCodeEdit(nullptr)
    , _isContainer(false)
    , _isKey(false) {

    setupUI();
}

void ProContainerKeyWidget::setupUI() {
}

void ProContainerKeyWidget::setupContainerUI() {
    while (QLayoutItem* item = _mainLayout->takeAt(0)) {
        if (item->widget())
            item->widget()->deleteLater();
        delete item;
    }

    QHBoxLayout* columnsLayout = new QHBoxLayout();
    columnsLayout->setSpacing(ui::constants::SPACING_COLUMNS);

    QWidget* leftColumn = new QWidget();
    QVBoxLayout* leftLayout = new QVBoxLayout(leftColumn);
    leftLayout->setContentsMargins(0, 0, 0, 0);
    leftLayout->setSpacing(ui::constants::SPACING_NORMAL);

    QGroupBox* containerGroup = createStandardGroupBox("Container Properties");
    QFormLayout* containerLayout = createStandardFormLayout();
    addLayoutToGroupBox(containerGroup, containerLayout);

    _containerMaxSizeEdit = createSpinBox(INT_MIN, INT_MAX, "Raw FISSION maximum container size field");
    containerLayout->addRow("Max Size:", _containerMaxSizeEdit);

    leftLayout->addWidget(containerGroup);
    leftLayout->addStretch();

    QWidget* rightColumn = new QWidget();
    QVBoxLayout* rightLayout = new QVBoxLayout(rightColumn);
    rightLayout->setContentsMargins(0, 0, 0, 0);
    rightLayout->setSpacing(ui::constants::SPACING_NORMAL);

    QGroupBox* flagsGroup = new QGroupBox("Container Animation");
    flagsGroup->setStyleSheet(ui::theme::styles::boldGroupBox());
    QVBoxLayout* flagsLayout = new QVBoxLayout(flagsGroup);
    flagsLayout->setContentsMargins(ui::constants::GROUP_MARGIN, ui::constants::GROUP_MARGIN_VERTICAL, ui::constants::GROUP_MARGIN, ui::constants::GROUP_MARGIN);
    flagsLayout->setSpacing(ui::constants::SPACING_TIGHT);

    _groundMagicHandsCheck = new QCheckBox("Use ground-level magic-hands animation");
    _groundMagicHandsCheck->setObjectName("containerGroundMagicHandsCheck");
    _groundMagicHandsCheck->setToolTip("FISSION container openFlags bit 0x01 selects the ground-level animation instead of the middle animation");
    connectCheckBox(_groundMagicHandsCheck);
    flagsLayout->addWidget(_groundMagicHandsCheck);

    rightLayout->addWidget(flagsGroup);
    rightLayout->addStretch();

    columnsLayout->addWidget(leftColumn, 1);
    columnsLayout->addWidget(rightColumn, 1);
    _mainLayout->addLayout(columnsLayout);
}

void ProContainerKeyWidget::setupKeyUI() {
    while (QLayoutItem* item = _mainLayout->takeAt(0)) {
        if (item->widget())
            item->widget()->deleteLater();
        delete item;
    }

    QGroupBox* keyGroup = createStandardGroupBox("Key Properties");
    QFormLayout* keyLayout = createStandardFormLayout();
    addLayoutToGroupBox(keyGroup, keyLayout);

    _keyCodeEdit = createSpinBox(INT_MIN, INT_MAX, "FISSION signed key code; -1 is the no-key-code sentinel");
    keyLayout->addRow("Key Code:", _keyCodeEdit);

    _mainLayout->addWidget(keyGroup);
    _mainLayout->addStretch();
}

void ProContainerKeyWidget::loadFromPro(const std::shared_ptr<Pro>& pro) {
    if (!pro || !canHandle(pro))
        return;

    _isContainer = (pro->itemType() == Pro::ITEM_TYPE::CONTAINER);
    _isKey = (pro->itemType() == Pro::ITEM_TYPE::KEY);

    if (_isContainer) {
        setupContainerUI();

        _containerData = pro->containerData;

        if (_containerMaxSizeEdit) {
            _containerMaxSizeEdit->setValue(static_cast<int32_t>(_containerData.maxSize));
        }

        if (_groundMagicHandsCheck)
            _groundMagicHandsCheck->setChecked((_containerData.openFlags & 0x01u) != 0);

    } else if (_isKey) {
        setupKeyUI();

        _keyData = pro->keyData;

        if (_keyCodeEdit) {
            _keyCodeEdit->setValue(_keyData.keyCode);
        }
    }
}

void ProContainerKeyWidget::saveToPro(std::shared_ptr<Pro>& pro) {
    if (!pro || !canHandle(pro))
        return;

    if (_isContainer) {
        if (_containerMaxSizeEdit) {
            _containerData.maxSize = static_cast<uint32_t>(_containerMaxSizeEdit->value());
        }

        _containerData.openFlags &= ~0x01u;
        if (_groundMagicHandsCheck && _groundMagicHandsCheck->isChecked())
            _containerData.openFlags |= 0x01u;

        pro->containerData = _containerData;

    } else if (_isKey) {
        if (_keyCodeEdit) {
            _keyData.keyCode = static_cast<int32_t>(_keyCodeEdit->value());
        }

        pro->keyData = _keyData;
    }
}

bool ProContainerKeyWidget::canHandle(const std::shared_ptr<Pro>& pro) const {
    return pro && pro->type() == Pro::OBJECT_TYPE::ITEM && (pro->itemType() == Pro::ITEM_TYPE::CONTAINER || pro->itemType() == Pro::ITEM_TYPE::KEY);
}

QString ProContainerKeyWidget::getTabLabel() const {
    if (_isContainer)
        return "Container";
    if (_isKey)
        return "Key";
    return "Common";
}

} // namespace geck
