#include "ProAmmoWidget.h"

#include "ui/GameEnums.h"
#include "ui/theme/ThemeManager.h"

#include <QFormLayout>
#include <QGroupBox>
#include <QVBoxLayout>
#include <climits>

namespace geck {

ProAmmoWidget::ProAmmoWidget(resource::GameResources& resources, QWidget* parent)
    : ProTabWidget(resources, parent)
    , _caliberCombo(nullptr)
    , _quantityEdit(nullptr)
    , _armorClassModifierEdit(nullptr)
    , _damageResistModifierEdit(nullptr)
    , _damageMultiplierEdit(nullptr)
    , _damageDivisorEdit(nullptr) {
    setupUI();
}

void ProAmmoWidget::setupUI() {
    QGroupBox* ammoGroup = createStandardGroupBox("Ammo Properties");
    ammoGroup->setStyleSheet(ui::theme::styles::boldGroupBox());
    QFormLayout* ammoLayout = createStandardFormLayout();
    addLayoutToGroupBox(ammoGroup, ammoLayout);

    _caliberCombo = createComboBox(game::enums::ammoCaliberTypes(_resources), "Ammo caliber or energy cell type");
    ammoLayout->addRow("Caliber:", _caliberCombo);

    _quantityEdit = createSpinBox(INT_MIN, INT_MAX, "Raw FISSION ammo quantity field");
    ammoLayout->addRow("Quantity:", _quantityEdit);

    _mainLayout->addWidget(ammoGroup);

    QGroupBox* modifierGroup = createStandardGroupBox("Combat Modifiers");
    modifierGroup->setStyleSheet(ui::theme::styles::boldGroupBox());
    QFormLayout* modifierLayout = createStandardFormLayout();
    addLayoutToGroupBox(modifierGroup, modifierLayout);

    _armorClassModifierEdit = createSpinBox(INT_MIN, INT_MAX, "FISSION armor-class adjustment (ac_adjust)");
    modifierLayout->addRow("AC Adjust:", _armorClassModifierEdit);

    _damageResistModifierEdit = createSpinBox(INT_MIN, INT_MAX, "FISSION damage-resistance adjustment (dr_adjust)");
    modifierLayout->addRow("DR Adjust:", _damageResistModifierEdit);

    _damageMultiplierEdit = createSpinBox(INT_MIN, INT_MAX, "FISSION damage multiplier (dam_mult)");
    modifierLayout->addRow("Damage Multiplier:", _damageMultiplierEdit);

    _damageDivisorEdit = createSpinBox(INT_MIN, INT_MAX, "Signed damage divisor (FISSION dam_div)");
    modifierLayout->addRow("Damage Divisor:", _damageDivisorEdit);

    _mainLayout->addWidget(modifierGroup);
    _mainLayout->addStretch();
}

void ProAmmoWidget::loadFromPro(const std::shared_ptr<Pro>& pro) {
    if (!pro || !canHandle(pro))
        return;

    _ammoData = pro->ammoData;

    setComboIndexSafe(_caliberCombo, _ammoData.caliber);
    if (_quantityEdit)
        _quantityEdit->setValue(static_cast<int32_t>(_ammoData.quantity));
    if (_armorClassModifierEdit)
        _armorClassModifierEdit->setValue(_ammoData.armorClassModifier);
    if (_damageResistModifierEdit)
        _damageResistModifierEdit->setValue(_ammoData.damageResistModifier);
    if (_damageMultiplierEdit)
        _damageMultiplierEdit->setValue(_ammoData.damageMultiplier);
    if (_damageDivisorEdit)
        _damageDivisorEdit->setValue(_ammoData.damageDivisor);
}

void ProAmmoWidget::saveToPro(std::shared_ptr<Pro>& pro) {
    if (!pro || !canHandle(pro))
        return;

    _ammoData.caliber = static_cast<uint32_t>(getComboIndex(_caliberCombo));
    if (_quantityEdit)
        _ammoData.quantity = static_cast<uint32_t>(_quantityEdit->value());
    if (_armorClassModifierEdit)
        _ammoData.armorClassModifier = _armorClassModifierEdit->value();
    if (_damageResistModifierEdit)
        _ammoData.damageResistModifier = _damageResistModifierEdit->value();
    if (_damageMultiplierEdit)
        _ammoData.damageMultiplier = _damageMultiplierEdit->value();
    if (_damageDivisorEdit)
        _ammoData.damageDivisor = _damageDivisorEdit->value();

    pro->ammoData = _ammoData;
}

bool ProAmmoWidget::canHandle(const std::shared_ptr<Pro>& pro) const {
    return pro && pro->type() == Pro::OBJECT_TYPE::ITEM && pro->itemType() == Pro::ITEM_TYPE::AMMO;
}

QString ProAmmoWidget::getTabLabel() const {
    return "Ammo";
}

} // namespace geck
