#include "ProWeaponWidget.h"
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <algorithm>
#include <climits>
#include <limits>
#include "ui/theme/ThemeManager.h"
#include "ui/GameEnums.h"

namespace geck {

ProWeaponWidget::ProWeaponWidget(resource::GameResources& resources, QWidget* parent)
    : ProTabWidget(resources, parent)
    , _weaponAnimationCombo(nullptr)
    , _weaponDamageMinEdit(nullptr)
    , _weaponDamageMaxEdit(nullptr)
    , _weaponDamageTypeCombo(nullptr)
    , _weaponAPPrimaryEdit(nullptr)
    , _weaponAPSecondaryEdit(nullptr)
    , _weaponRangePrimaryEdit(nullptr)
    , _weaponRangeSecondaryEdit(nullptr)
    , _weaponMinStrengthEdit(nullptr)
    , _weaponProjectilePIDEdit(nullptr)
    , _weaponCriticalFailEdit(nullptr)
    , _weaponPerkCombo(nullptr)
    , _weaponBurstRoundsEdit(nullptr)
    , _weaponAmmoTypeCombo(nullptr)
    , _weaponAmmoPIDEdit(nullptr)
    , _weaponAmmoCapacityEdit(nullptr)
    , _weaponSoundIdEdit(nullptr)
    , _weaponAIPriorityLabel(nullptr) {

    setupUI();
}

void ProWeaponWidget::setupUI() {
    QHBoxLayout* columnsLayout = new QHBoxLayout();
    columnsLayout->setSpacing(ui::constants::SPACING_COLUMNS);

    QWidget* leftColumn = new QWidget();
    QVBoxLayout* leftLayout = new QVBoxLayout(leftColumn);
    leftLayout->setContentsMargins(0, 0, 0, 0);
    leftLayout->setSpacing(ui::constants::SPACING_NORMAL);

    QWidget* rightColumn = new QWidget();
    QVBoxLayout* rightLayout = new QVBoxLayout(rightColumn);
    rightLayout->setContentsMargins(0, 0, 0, 0);
    rightLayout->setSpacing(ui::constants::SPACING_NORMAL);

    // === LEFT COLUMN: Damage & Attack ===

    QFormLayout* basicLayout = createStandardFormLayout();

    _weaponAnimationCombo = createComboBox(game::enums::weaponAnimations(), "Weapon animation type");
    connect(_weaponAnimationCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
        this, &ProWeaponWidget::updateAIPriority);
    basicLayout->addRow("Animation:", _weaponAnimationCombo);

    _weaponDamageMinEdit = createSpinBox(INT_MIN, INT_MAX, "Raw FISSION minimum damage field");
    connect(_weaponDamageMinEdit, QOverload<int>::of(&QSpinBox::valueChanged),
        this, &ProWeaponWidget::updateAIPriority);
    basicLayout->addRow("Min Damage:", _weaponDamageMinEdit);

    _weaponDamageMaxEdit = createSpinBox(INT_MIN, INT_MAX, "Raw FISSION maximum damage field");
    connect(_weaponDamageMaxEdit, QOverload<int>::of(&QSpinBox::valueChanged),
        this, &ProWeaponWidget::updateAIPriority);
    basicLayout->addRow("Max Damage:", _weaponDamageMaxEdit);

    _weaponDamageTypeCombo = createComboBox(game::enums::damageTypes7(_resources), "Damage type");
    basicLayout->addRow("Damage Type:", _weaponDamageTypeCombo);

    leftLayout->addWidget(createBoldGroupBox("Weapon Param", basicLayout));

    QFormLayout* apLayout = createStandardFormLayout();

    _weaponAPPrimaryEdit = createSpinBox(INT_MIN, INT_MAX, "Primary attack action-point cost");
    apLayout->addRow("AP Primary:", _weaponAPPrimaryEdit);

    _weaponAPSecondaryEdit = createSpinBox(INT_MIN, INT_MAX, "Secondary attack action-point cost");
    apLayout->addRow("AP Secondary:", _weaponAPSecondaryEdit);

    leftLayout->addWidget(createBoldGroupBox("AP Cost Attack", apLayout));

    QFormLayout* rangeLayout = createStandardFormLayout();

    _weaponRangePrimaryEdit = createSpinBox(INT_MIN, INT_MAX, "Primary attack range");
    rangeLayout->addRow("Range Primary:", _weaponRangePrimaryEdit);

    _weaponRangeSecondaryEdit = createSpinBox(INT_MIN, INT_MAX, "Secondary attack range");
    rangeLayout->addRow("Range Secondary:", _weaponRangeSecondaryEdit);

    leftLayout->addWidget(createBoldGroupBox("Range Attack", rangeLayout));
    leftLayout->addStretch();

    // === RIGHT COLUMN: Advanced Properties ===

    QFormLayout* reqLayout = createStandardFormLayout();

    _weaponMinStrengthEdit = createSpinBox(INT_MIN, INT_MAX, "Minimum strength required");
    reqLayout->addRow("Min Strength:", _weaponMinStrengthEdit);

    _weaponProjectilePIDEdit = createSpinBox(INT_MIN, INT_MAX, "FISSION signed projectile prototype PID; -1 means no projectile");
    reqLayout->addRow("Projectile PID:", _weaponProjectilePIDEdit);

    _weaponCriticalFailEdit = createSpinBox(INT_MIN, INT_MAX, "FISSION critical-failure table index; valid indices are 0-6 and -1 uses table 0 at runtime");
    reqLayout->addRow("Critical Failure Table:", _weaponCriticalFailEdit);

    _weaponPerkCombo = createComboBox(game::enums::weaponPerkOptions(_resources),
        "Special perk associated with weapon");
    reqLayout->addRow("Perk:", _weaponPerkCombo);

    rightLayout->addWidget(createBoldGroupBox("Requirements & Special", reqLayout));

    QFormLayout* ammoLayout = createStandardFormLayout();

    _weaponBurstRoundsEdit = createSpinBox(INT_MIN, INT_MAX, "Number of rounds per burst");
    ammoLayout->addRow("Burst Rounds:", _weaponBurstRoundsEdit);

    _weaponAmmoTypeCombo = createComboBox(game::enums::ammoCaliberTypes(_resources),
        "FISSION weapon caliber / ammunition caliber");
    ammoLayout->addRow("Caliber:", _weaponAmmoTypeCombo);

    _weaponAmmoPIDEdit = createSpinBox(INT_MIN, INT_MAX, "FISSION signed ammunition prototype PID; -1 means no ammunition prototype");
    ammoLayout->addRow("Ammo PID:", _weaponAmmoPIDEdit);

    _weaponAmmoCapacityEdit = createSpinBox(INT_MIN, INT_MAX, "Maximum ammunition capacity");
    ammoLayout->addRow("Ammo Capacity:", _weaponAmmoCapacityEdit);

    rightLayout->addWidget(createBoldGroupBox("Ammo & Burst", ammoLayout));

    QGroupBox* miscGroup = createStandardGroupBox("Misc Properties");
    QFormLayout* miscLayout = createStandardFormLayout();
    addLayoutToGroupBox(miscGroup, miscLayout);

    _weaponSoundIdEdit = createSpinBox(0, 255, "Sound ID for weapon");
    miscLayout->addRow("Sound ID:", _weaponSoundIdEdit);

    _weaponAIPriorityLabel = new QLabel("0");
    _weaponAIPriorityLabel->setStyleSheet(ui::theme::styles::emphasisLabel());
    _weaponAIPriorityLabel->setToolTip("AI Priority = average damage + range (used by AI to select best weapon)");
    miscLayout->addRow("AI Priority:", _weaponAIPriorityLabel);

    rightLayout->addWidget(miscGroup);
    rightLayout->addStretch();

    columnsLayout->addWidget(leftColumn, 1);
    columnsLayout->addWidget(rightColumn, 1);
    _mainLayout->addLayout(columnsLayout);
}

void ProWeaponWidget::loadFromPro(const std::shared_ptr<Pro>& pro) {
    if (!pro || !canHandle(pro))
        return;

    _weaponData = pro->weaponData;

    setComboIndexSafe(_weaponAnimationCombo, _weaponData.animationCode);
    if (_weaponDamageMinEdit)
        _weaponDamageMinEdit->setValue(static_cast<int32_t>(_weaponData.damageMin));
    if (_weaponDamageMaxEdit)
        _weaponDamageMaxEdit->setValue(static_cast<int32_t>(_weaponData.damageMax));
    setComboIndexSafe(_weaponDamageTypeCombo, _weaponData.damageType);
    if (_weaponRangePrimaryEdit)
        _weaponRangePrimaryEdit->setValue(static_cast<int32_t>(_weaponData.rangePrimary));
    if (_weaponRangeSecondaryEdit)
        _weaponRangeSecondaryEdit->setValue(static_cast<int32_t>(_weaponData.rangeSecondary));
    if (_weaponProjectilePIDEdit)
        _weaponProjectilePIDEdit->setValue(static_cast<int32_t>(_weaponData.projectilePID));
    if (_weaponMinStrengthEdit)
        _weaponMinStrengthEdit->setValue(static_cast<int32_t>(_weaponData.minimumStrength));
    if (_weaponAPPrimaryEdit)
        _weaponAPPrimaryEdit->setValue(static_cast<int32_t>(_weaponData.actionCostPrimary));
    if (_weaponAPSecondaryEdit)
        _weaponAPSecondaryEdit->setValue(static_cast<int32_t>(_weaponData.actionCostSecondary));
    if (_weaponCriticalFailEdit)
        _weaponCriticalFailEdit->setValue(static_cast<int32_t>(_weaponData.criticalFailureType));
    setComboValue(_weaponPerkCombo, static_cast<int32_t>(_weaponData.perk));
    if (_weaponBurstRoundsEdit)
        _weaponBurstRoundsEdit->setValue(static_cast<int32_t>(_weaponData.burstRounds));
    setComboIndexSafe(_weaponAmmoTypeCombo, _weaponData.ammoType);
    if (_weaponAmmoPIDEdit)
        _weaponAmmoPIDEdit->setValue(static_cast<int32_t>(_weaponData.ammoPID));
    if (_weaponAmmoCapacityEdit)
        _weaponAmmoCapacityEdit->setValue(static_cast<int32_t>(_weaponData.ammoCapacity));
    if (_weaponSoundIdEdit)
        _weaponSoundIdEdit->setValue(static_cast<int>(_weaponData.soundId));

    updateAIPriority();
}

void ProWeaponWidget::saveToPro(std::shared_ptr<Pro>& pro) {
    if (!pro || !canHandle(pro))
        return;

    _weaponData.animationCode = static_cast<uint32_t>(getComboIndex(_weaponAnimationCombo));
    if (_weaponDamageMinEdit)
        _weaponData.damageMin = static_cast<uint32_t>(_weaponDamageMinEdit->value());
    if (_weaponDamageMaxEdit)
        _weaponData.damageMax = static_cast<uint32_t>(_weaponDamageMaxEdit->value());
    _weaponData.damageType = static_cast<uint32_t>(getComboIndex(_weaponDamageTypeCombo));
    if (_weaponRangePrimaryEdit)
        _weaponData.rangePrimary = static_cast<uint32_t>(_weaponRangePrimaryEdit->value());
    if (_weaponRangeSecondaryEdit)
        _weaponData.rangeSecondary = static_cast<uint32_t>(_weaponRangeSecondaryEdit->value());
    if (_weaponProjectilePIDEdit)
        _weaponData.projectilePID = static_cast<int32_t>(_weaponProjectilePIDEdit->value());
    if (_weaponMinStrengthEdit)
        _weaponData.minimumStrength = static_cast<uint32_t>(_weaponMinStrengthEdit->value());
    if (_weaponAPPrimaryEdit)
        _weaponData.actionCostPrimary = static_cast<uint32_t>(_weaponAPPrimaryEdit->value());
    if (_weaponAPSecondaryEdit)
        _weaponData.actionCostSecondary = static_cast<uint32_t>(_weaponAPSecondaryEdit->value());
    if (_weaponCriticalFailEdit)
        _weaponData.criticalFailureType = _weaponCriticalFailEdit->value();
    int weaponPerk = getComboValue(_weaponPerkCombo, fallout::NO_ITEM_PERK);
    _weaponData.perk = static_cast<uint32_t>(weaponPerk);
    if (_weaponBurstRoundsEdit)
        _weaponData.burstRounds = static_cast<uint32_t>(_weaponBurstRoundsEdit->value());
    _weaponData.ammoType = static_cast<uint32_t>(getComboIndex(_weaponAmmoTypeCombo));
    if (_weaponAmmoPIDEdit)
        _weaponData.ammoPID = static_cast<int32_t>(_weaponAmmoPIDEdit->value());
    if (_weaponAmmoCapacityEdit)
        _weaponData.ammoCapacity = static_cast<uint32_t>(_weaponAmmoCapacityEdit->value());
    if (_weaponSoundIdEdit)
        _weaponData.soundId = static_cast<uint8_t>(_weaponSoundIdEdit->value());

    pro->weaponData = _weaponData;
}

bool ProWeaponWidget::canHandle(const std::shared_ptr<Pro>& pro) const {
    return pro && pro->type() == Pro::OBJECT_TYPE::ITEM && pro->itemType() == Pro::ITEM_TYPE::WEAPON;
}

QString ProWeaponWidget::getTabLabel() const {
    return "Weapon";
}

void ProWeaponWidget::updateAIPriority() {
    if (_weaponAIPriorityLabel) {
        _weaponAIPriorityLabel->setText(QString::number(calculateAIPriority()));
    }
}

int ProWeaponWidget::calculateAIPriority() const {
    int64_t averageDamage = 0;
    int64_t range = 0;

    if (_weaponDamageMinEdit && _weaponDamageMaxEdit) {
        averageDamage = (static_cast<int64_t>(_weaponDamageMinEdit->value())
            + static_cast<int64_t>(_weaponDamageMaxEdit->value())) / 2;
    }

    if (_weaponRangePrimaryEdit)
        range = _weaponRangePrimaryEdit->value();

    const int64_t priority = averageDamage + range;
    return static_cast<int>(std::clamp(priority,
        static_cast<int64_t>(std::numeric_limits<int>::min()),
        static_cast<int64_t>(std::numeric_limits<int>::max())));
}

} // namespace geck
