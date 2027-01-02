#include "ProMiscItemWidget.h"

#include "ui/theme/ThemeManager.h"

#include <QFormLayout>
#include <QGroupBox>
#include <QVBoxLayout>
#include <climits>

namespace geck {

ProMiscItemWidget::ProMiscItemWidget(resource::GameResources& resources, QWidget* parent)
    : ProTabWidget(resources, parent)
    , _powerTypeEdit(nullptr)
    , _powerTypePidEdit(nullptr)
    , _chargesEdit(nullptr) {
    setupUI();
}

void ProMiscItemWidget::setupUI() {
    QGroupBox* miscGroup = createStandardGroupBox("Misc Item Properties");
    miscGroup->setStyleSheet(ui::theme::styles::boldGroupBox());
    QFormLayout* miscLayout = createStandardFormLayout();
    addLayoutToGroupBox(miscGroup, miscLayout);

    _powerTypeEdit = createSpinBox(INT_MIN, INT_MAX, "Raw FISSION power type field");
    miscLayout->addRow("Power Type:", _powerTypeEdit);

    _powerTypePidEdit = createSpinBox(INT_MIN, INT_MAX,
        "FISSION signed prototype PID of the item that supplies power; -1 means no power source");
    miscLayout->addRow("Power Source PID:", _powerTypePidEdit);

    _chargesEdit = createSpinBox(INT_MIN, INT_MAX, "Raw FISSION charges field");
    miscLayout->addRow("Charges:", _chargesEdit);

    _mainLayout->addWidget(miscGroup);
    _mainLayout->addStretch();
}

void ProMiscItemWidget::loadFromPro(const std::shared_ptr<Pro>& pro) {
    if (!pro || !canHandle(pro))
        return;

    _miscData = pro->miscData;

    if (_powerTypeEdit)
        _powerTypeEdit->setValue(static_cast<int32_t>(_miscData.powerType));
    if (_powerTypePidEdit)
        _powerTypePidEdit->setValue(_miscData.powerTypePid);
    if (_chargesEdit)
        _chargesEdit->setValue(static_cast<int32_t>(_miscData.charges));
}

void ProMiscItemWidget::saveToPro(std::shared_ptr<Pro>& pro) {
    if (!pro || !canHandle(pro))
        return;

    if (_powerTypeEdit)
        _miscData.powerType = static_cast<uint32_t>(_powerTypeEdit->value());
    if (_powerTypePidEdit)
        _miscData.powerTypePid = _powerTypePidEdit->value();
    if (_chargesEdit)
        _miscData.charges = static_cast<uint32_t>(_chargesEdit->value());

    pro->miscData = _miscData;
}

bool ProMiscItemWidget::canHandle(const std::shared_ptr<Pro>& pro) const {
    return pro && pro->type() == Pro::OBJECT_TYPE::ITEM && pro->itemType() == Pro::ITEM_TYPE::MISC;
}

QString ProMiscItemWidget::getTabLabel() const {
    return "Misc Item";
}

} // namespace geck
