#include "ProCommonFieldsWidget.h"
#include "resource/GameResources.h"
#include "ui/theme/ThemeManager.h"
#include "ui/GameEnums.h"
#include <QApplication>
#include <QFrame>
#include <QLabel>
#include <QVariant>
#include <spdlog/spdlog.h>

namespace geck {

namespace {

constexpr uint32_t objectFlagMask() {
    using Flag = Pro::ProtoFlags;
    return static_cast<uint32_t>(Flag::FLAT)
        | static_cast<uint32_t>(Flag::NO_BLOCK)
        | static_cast<uint32_t>(Flag::MULTIHEX)
        | static_cast<uint32_t>(Flag::NO_HIGHLIGHT)
        | static_cast<uint32_t>(Flag::TRANS_RED)
        | static_cast<uint32_t>(Flag::TRANS_NONE)
        | static_cast<uint32_t>(Flag::TRANS_WALL)
        | static_cast<uint32_t>(Flag::TRANS_GLASS)
        | static_cast<uint32_t>(Flag::TRANS_STEAM)
        | static_cast<uint32_t>(Flag::TRANS_ENERGY)
        | static_cast<uint32_t>(Flag::WALL_TRANS_END)
        | static_cast<uint32_t>(Flag::LIGHT_THRU)
        | static_cast<uint32_t>(Flag::SHOOT_THRU);
}

constexpr uint32_t itemExtendedFlagMask() {
    using Flag = Pro::ExtendedItemFlags;
    return 0xFFu
        | static_cast<uint32_t>(Flag::BIG_GUN)
        | static_cast<uint32_t>(Flag::TWO_HANDED)
        | static_cast<uint32_t>(Flag::CAN_USE)
        | static_cast<uint32_t>(Flag::CAN_USE_ON)
        | static_cast<uint32_t>(Flag::CAN_TALK_TO)
        | static_cast<uint32_t>(Flag::CAN_PICK_UP)
        | static_cast<uint32_t>(Flag::ITEM_HIDDEN);
}

void setNumericComboValue(QComboBox* combo, int32_t value) {
    if (!combo)
        return;

    for (int i = 0; i < combo->count(); ++i) {
        if (combo->itemData(i).toLongLong() == value) {
            combo->setCurrentIndex(i);
            return;
        }
    }

    combo->addItem(QString("Unknown (%1)").arg(value), QVariant::fromValue<qlonglong>(value));
    combo->setCurrentIndex(combo->count() - 1);
}

int32_t numericComboValue(const QComboBox* combo, int32_t fallback) {
    if (!combo || combo->currentIndex() < 0)
        return fallback;

    const QVariant value = combo->currentData();
    return value.isValid() ? static_cast<int32_t>(value.toLongLong()) : combo->currentIndex();
}

} // namespace

ProCommonFieldsWidget::ProCommonFieldsWidget(resource::GameResources& resources, QWidget* parent)
    : QWidget(parent)
    , _mainLayout(nullptr)
    , _lightingGroup(nullptr)
    , _objectFlagsGroup(nullptr)
    , _extendedFlagsGroup(nullptr)
    , _itemFieldsGroup(nullptr)
    , _lightRadiusLabel(nullptr)
    , _lightRadiusEdit(nullptr)
    , _lightIntensityLabel(nullptr)
    , _lightIntensityEdit(nullptr)
    , _resources(resources) {
    setupUI();
}

void ProCommonFieldsWidget::setupUI() {
    _mainLayout = new QVBoxLayout(this);
    _mainLayout->setSpacing(ui::constants::SPACING_NORMAL);
    _mainLayout->setContentsMargins(ui::constants::COMPACT_MARGIN, ui::constants::COMPACT_MARGIN, ui::constants::COMPACT_MARGIN, ui::constants::COMPACT_MARGIN);

    QHBoxLayout* columnsLayout = new QHBoxLayout();
    columnsLayout->setSpacing(ui::constants::SPACING_NORMAL);

    // === LEFT COLUMN ===
    QVBoxLayout* leftColumn = new QVBoxLayout();
    leftColumn->setSpacing(ui::constants::SPACING_FORM);

    // Item Properties group is only shown for item types
    _itemFieldsGroup = new QGroupBox("Item Properties", this);
    _itemFieldsGroup->setStyleSheet(ui::theme::styles::boldGroupBox());
    auto itemLayout = new QFormLayout(_itemFieldsGroup);
    itemLayout->setContentsMargins(ui::constants::GROUP_MARGIN, ui::constants::GROUP_MARGIN_VERTICAL, ui::constants::GROUP_MARGIN, ui::constants::GROUP_MARGIN);
    setupItemFields(itemLayout);
    leftColumn->addWidget(_itemFieldsGroup);
    _itemFieldsGroup->setVisible(false);

    _objectFlagsGroup = new QGroupBox("Object Flags", this);
    _objectFlagsGroup->setStyleSheet(ui::theme::styles::boldGroupBox());
    auto flagsLayout = new QFormLayout(_objectFlagsGroup);
    flagsLayout->setContentsMargins(ui::constants::GROUP_MARGIN, ui::constants::GROUP_MARGIN_VERTICAL, ui::constants::GROUP_MARGIN, ui::constants::GROUP_MARGIN);
    setupObjectFlags(flagsLayout);
    leftColumn->addWidget(_objectFlagsGroup);

    leftColumn->addStretch();

    // === RIGHT COLUMN ===
    QVBoxLayout* rightColumn = new QVBoxLayout();
    rightColumn->setSpacing(ui::constants::SPACING_FORM);

    _lightingGroup = new QGroupBox("Lighting & Transparency", this);
    _lightingGroup->setStyleSheet(ui::theme::styles::boldGroupBox());
    auto lightingLayout = new QFormLayout(_lightingGroup);
    lightingLayout->setContentsMargins(ui::constants::GROUP_MARGIN, ui::constants::GROUP_MARGIN_VERTICAL, ui::constants::GROUP_MARGIN, ui::constants::GROUP_MARGIN);
    setupLightingFields(lightingLayout);
    rightColumn->addWidget(_lightingGroup);

    _extendedFlagsGroup = new QGroupBox("Item Flags & Animation Control", this);
    _extendedFlagsGroup->setStyleSheet(ui::theme::styles::boldGroupBox());
    auto extFlagsLayout = new QFormLayout(_extendedFlagsGroup);
    extFlagsLayout->setContentsMargins(ui::constants::GROUP_MARGIN, ui::constants::GROUP_MARGIN_VERTICAL, ui::constants::GROUP_MARGIN, ui::constants::GROUP_MARGIN);
    setupExtendedFlags(extFlagsLayout);
    rightColumn->addWidget(_extendedFlagsGroup);

    rightColumn->addStretch();

    columnsLayout->addLayout(leftColumn, 1);
    columnsLayout->addLayout(rightColumn, 1);
    _mainLayout->addLayout(columnsLayout);
}

void ProCommonFieldsWidget::setupLightingFields(QFormLayout* layout) {
    _lightRadiusEdit = createSpinBox(INT_MIN, INT_MAX, "Raw FISSION light-distance field; normal game values are 0-8 hexes");
    connectSpinBox(_lightRadiusEdit);
    _lightRadiusLabel = new QLabel(tr("Radius (hexes):"), this);
    _lightRadiusLabel->setObjectName(QStringLiteral("protoLightDistanceLabel"));
    layout->addRow(_lightRadiusLabel, _lightRadiusEdit);

    _lightIntensityEdit = createSpinBox(INT_MIN, INT_MAX, "Raw FISSION light-intensity field; normal game values are 0-65536");
    connectSpinBox(_lightIntensityEdit);
    _lightIntensityLabel = new QLabel(tr("Intensity:"), this);
    _lightIntensityLabel->setObjectName(QStringLiteral("protoLightIntensityLabel"));
    layout->addRow(_lightIntensityLabel, _lightIntensityEdit);

    auto separator = new QFrame();
    separator->setFrameShape(QFrame::HLine);
    separator->setFrameShadow(QFrame::Sunken);
    layout->addRow(separator);

    auto transLabel = new QLabel("<b>Transparency Type:</b>");
    layout->addRow(transLabel);

    _transNoneCheck = new QCheckBox("Opaque", this);
    connectCheckBox(_transNoneCheck);
    layout->addRow(_transNoneCheck);

    _transWallCheck = new QCheckBox("Wall", this);
    connectCheckBox(_transWallCheck);
    layout->addRow(_transWallCheck);

    _transGlassCheck = new QCheckBox("Glass", this);
    connectCheckBox(_transGlassCheck);
    layout->addRow(_transGlassCheck);

    _transRedCheck = new QCheckBox("Red", this);
    connectCheckBox(_transRedCheck);
    layout->addRow(_transRedCheck);

    _transSteamCheck = new QCheckBox("Steam", this);
    connectCheckBox(_transSteamCheck);
    layout->addRow(_transSteamCheck);

    _transEnergyCheck = new QCheckBox("Energy", this);
    connectCheckBox(_transEnergyCheck);
    layout->addRow(_transEnergyCheck);

    _wallTransEndCheck = new QCheckBox("Wall Transparency End", this);
    _wallTransEndCheck->setObjectName("protoWallTransparencyEndCheck");
    _wallTransEndCheck->setToolTip("Marks the end of wall transparency for this prototype");
    connectCheckBox(_wallTransEndCheck);
    layout->addRow(_wallTransEndCheck);
}

void ProCommonFieldsWidget::setupObjectFlags(QFormLayout* layout) {
    _flatCheck = new QCheckBox("Flat", this);
    _flatCheck->setObjectName(QStringLiteral("protoFlatFlagCheck"));
    _flatCheck->setToolTip("Object is rendered flat with tiles (no height)");
    connectCheckBox(_flatCheck);
    layout->addRow(_flatCheck);

    _noBlockCheck = new QCheckBox("No Block", this);
    _noBlockCheck->setToolTip("Does not block character movement");
    connectCheckBox(_noBlockCheck);
    layout->addRow(_noBlockCheck);

    _multiHexCheck = new QCheckBox("Multi-hex", this);
    _multiHexCheck->setToolTip("Object occupies multiple hexes");
    connectCheckBox(_multiHexCheck);
    layout->addRow(_multiHexCheck);

    _noHighlightCheck = new QCheckBox("No Highlight", this);
    _noHighlightCheck->setToolTip("Cannot be highlighted by mouse cursor");
    connectCheckBox(_noHighlightCheck);
    layout->addRow(_noHighlightCheck);

    _lightThruCheck = new QCheckBox("Light Through", this);
    _lightThruCheck->setToolTip("Light can pass through this object");
    connectCheckBox(_lightThruCheck);
    layout->addRow(_lightThruCheck);

    _shootThruCheck = new QCheckBox("Shoot Through", this);
    _shootThruCheck->setToolTip("Projectiles can pass through this object");
    connectCheckBox(_shootThruCheck);
    layout->addRow(_shootThruCheck);
}

void ProCommonFieldsWidget::setupExtendedFlags(QFormLayout* layout) {
    _animationPrimaryEdit = createSpinBox(0, 15, "Primary attack animation index (0-15)");
    connectSpinBox(_animationPrimaryEdit);
    layout->addRow("Primary Animation:", _animationPrimaryEdit);

    _animationSecondaryEdit = createSpinBox(0, 15, "Secondary attack animation index (0-15)");
    connectSpinBox(_animationSecondaryEdit);
    layout->addRow("Secondary Animation:", _animationSecondaryEdit);

    _bigGunCheck = new QCheckBox("Big Guns", this);
    _bigGunCheck->setObjectName("itemBigGunFlagCheck");
    _bigGunCheck->setToolTip("Use the Big Guns skill for this weapon");
    connectCheckBox(_bigGunCheck);
    layout->addRow(_bigGunCheck);

    _twoHandedCheck = new QCheckBox("Two-Handed", this);
    _twoHandedCheck->setObjectName("itemTwoHandedFlagCheck");
    _twoHandedCheck->setToolTip("Requires both hands");
    connectCheckBox(_twoHandedCheck);
    layout->addRow(_twoHandedCheck);

    _canUseCheck = new QCheckBox("Can Use", this);
    _canUseCheck->setObjectName("itemCanUseFlagCheck");
    _canUseCheck->setToolTip("Item may be used directly");
    connectCheckBox(_canUseCheck);
    layout->addRow(_canUseCheck);

    _canUseOnCheck = new QCheckBox("Can Use On", this);
    _canUseOnCheck->setObjectName("itemCanUseOnFlagCheck");
    _canUseOnCheck->setToolTip("Item may be used on a target");
    connectCheckBox(_canUseOnCheck);
    layout->addRow(_canUseOnCheck);

    _canTalkToCheck = new QCheckBox("Can Talk To", this);
    _canTalkToCheck->setObjectName("itemCanTalkToFlagCheck");
    _canTalkToCheck->setToolTip("Item supports the talk-to interaction flag");
    connectCheckBox(_canTalkToCheck);
    layout->addRow(_canTalkToCheck);

    _canPickUpCheck = new QCheckBox("Can Pick Up", this);
    _canPickUpCheck->setObjectName("itemCanPickUpFlagCheck");
    _canPickUpCheck->setToolTip("Item can be picked up");
    connectCheckBox(_canPickUpCheck);
    layout->addRow(_canPickUpCheck);

    _hiddenItemCheck = new QCheckBox("Hidden / Integral Item", this);
    _hiddenItemCheck->setObjectName("itemHiddenFlagCheck");
    _hiddenItemCheck->setToolTip("Integral item counts toward weight and cannot be dropped");
    connectCheckBox(_hiddenItemCheck);
    layout->addRow(_hiddenItemCheck);
}

void ProCommonFieldsWidget::setupItemFields(QFormLayout* layout) {
    _sidEdit = createSpinBox(INT_MIN, INT_MAX, "FISSION signed script index; -1 means no script");
    connectSpinBox(_sidEdit);
    layout->addRow("Script ID:", _sidEdit);

    _materialCombo = createMaterialComboBox("Material type affects sound and destruction");
    connectComboBox(_materialCombo);
    layout->addRow("Material:", _materialCombo);

    _itemSizeEdit = createSpinBox(INT_MIN, INT_MAX, "FISSION item size field (not container capacity)");
    connectSpinBox(_itemSizeEdit);
    layout->addRow("Item Size:", _itemSizeEdit);

    // Weight stored as pounds * 16
    _weightEdit = createSpinBox(INT_MIN, INT_MAX, "Raw FISSION signed weight field (pounds * 16)");
    connectSpinBox(_weightEdit);
    layout->addRow("Weight:", _weightEdit);

    _basePriceEdit = createSpinBox(INT_MIN, INT_MAX, "Raw FISSION signed base-price field in bottle caps");
    connectSpinBox(_basePriceEdit);
    layout->addRow("Base Price:", _basePriceEdit);

    _soundIdEdit = createSpinBox(0, MAX_SOUND_ID, "Sound effect ID (0-255)");
    connectSpinBox(_soundIdEdit);
    layout->addRow("Sound ID:", _soundIdEdit);
}

void ProCommonFieldsWidget::loadFromPro(const std::shared_ptr<Pro>& pro) {
    if (!pro) {
        spdlog::warn("ProCommonFieldsWidget::loadFromPro - null PRO object");
        return;
    }

    _pro = pro;

    const bool isTile = pro->type() == Pro::OBJECT_TYPE::TILE;
    _lightRadiusEdit->setValue(static_cast<int32_t>(pro->header.light_distance));
    _lightIntensityEdit->setValue(static_cast<int32_t>(pro->header.light_intensity));
    _lightRadiusEdit->setVisible(!isTile);
    _lightRadiusLabel->setVisible(!isTile);
    _lightIntensityEdit->setVisible(!isTile);
    _lightIntensityLabel->setVisible(!isTile);
    _lightingGroup->setTitle(isTile ? tr("Transparency Flags") : tr("Lighting & Transparency"));

    // TILE stores ProtoFlags in its own tileData.flags word. The same known
    // FISSION ProtoFlags controls apply, while saveObjectFlags preserves every
    // bit outside the documented mask.
    _objectFlagsGroup->setVisible(true);
    _originalObjectFlags = isTile ? pro->tileData.flags : pro->header.flags;
    loadObjectFlags(_originalObjectFlags);

    if (pro->type() == Pro::OBJECT_TYPE::ITEM) {
        _sidEdit->setValue(static_cast<int32_t>(pro->commonItemData.SID));
        setNumericComboValue(_materialCombo, static_cast<int32_t>(pro->commonItemData.materialId));
        _itemSizeEdit->setValue(static_cast<int32_t>(pro->commonItemData.itemSize));
        _weightEdit->setValue(static_cast<int32_t>(pro->commonItemData.weight));
        _basePriceEdit->setValue(static_cast<int32_t>(pro->commonItemData.basePrice));
        _soundIdEdit->setValue(pro->commonItemData.soundId);
        _originalExtendedFlags = pro->commonItemData.flagsExt;
        loadExtendedFlags(pro->commonItemData.flagsExt);
    }
}

void ProCommonFieldsWidget::saveToPro(std::shared_ptr<Pro>& pro) {
    if (!pro) {
        spdlog::warn("ProCommonFieldsWidget::saveToPro - null PRO object");
        return;
    }

    const bool isTile = pro->type() == Pro::OBJECT_TYPE::TILE;
    if (!isTile) {
        pro->header.light_distance = static_cast<uint32_t>(_lightRadiusEdit->value());
        pro->header.light_intensity = static_cast<uint32_t>(_lightIntensityEdit->value());
        pro->header.flags = saveObjectFlags();
    } else {
        pro->tileData.flags = saveObjectFlags();
    }

    if (pro->type() == Pro::OBJECT_TYPE::ITEM) {
        pro->commonItemData.SID = static_cast<uint32_t>(_sidEdit->value());
        pro->commonItemData.materialId = static_cast<uint32_t>(numericComboValue(_materialCombo, static_cast<int32_t>(pro->commonItemData.materialId)));
        pro->commonItemData.itemSize = static_cast<uint32_t>(_itemSizeEdit->value());
        pro->commonItemData.weight = static_cast<uint32_t>(_weightEdit->value());
        pro->commonItemData.basePrice = static_cast<uint32_t>(_basePriceEdit->value());
        pro->commonItemData.soundId = static_cast<uint8_t>(_soundIdEdit->value());
        pro->commonItemData.flagsExt = saveExtendedFlags();
    }
}

void ProCommonFieldsWidget::setItemFieldsVisible(bool isItem) {
    _itemFieldsGroup->setVisible(isItem);
    // These packed animation nibbles are edited through the item extended-flags field only.
    _extendedFlagsGroup->setVisible(isItem);
}

int32_t ProCommonFieldsWidget::getPID() const {
    return 0;
}

void ProCommonFieldsWidget::setPID([[maybe_unused]] int32_t pid) {
    Q_UNUSED(pid);
}

void ProCommonFieldsWidget::loadObjectFlags(uint32_t flags) {
    _flatCheck->setChecked(Pro::hasFlag(flags, Pro::ProtoFlags::FLAT));
    _noBlockCheck->setChecked(Pro::hasFlag(flags, Pro::ProtoFlags::NO_BLOCK));
    _multiHexCheck->setChecked(Pro::hasFlag(flags, Pro::ProtoFlags::MULTIHEX));
    _noHighlightCheck->setChecked(Pro::hasFlag(flags, Pro::ProtoFlags::NO_HIGHLIGHT));
    _transRedCheck->setChecked(Pro::hasFlag(flags, Pro::ProtoFlags::TRANS_RED));
    _transNoneCheck->setChecked(Pro::hasFlag(flags, Pro::ProtoFlags::TRANS_NONE));
    _transWallCheck->setChecked(Pro::hasFlag(flags, Pro::ProtoFlags::TRANS_WALL));
    _transGlassCheck->setChecked(Pro::hasFlag(flags, Pro::ProtoFlags::TRANS_GLASS));
    _transSteamCheck->setChecked(Pro::hasFlag(flags, Pro::ProtoFlags::TRANS_STEAM));
    _transEnergyCheck->setChecked(Pro::hasFlag(flags, Pro::ProtoFlags::TRANS_ENERGY));
    _wallTransEndCheck->setChecked(Pro::hasFlag(flags, Pro::ProtoFlags::WALL_TRANS_END));
    _lightThruCheck->setChecked(Pro::hasFlag(flags, Pro::ProtoFlags::LIGHT_THRU));
    _shootThruCheck->setChecked(Pro::hasFlag(flags, Pro::ProtoFlags::SHOOT_THRU));
}

void ProCommonFieldsWidget::loadExtendedFlags(uint32_t flagsExt) {
    _animationPrimaryEdit->setValue(Pro::getAnimationPrimary(flagsExt));
    _animationSecondaryEdit->setValue(Pro::getAnimationSecondary(flagsExt));
    _bigGunCheck->setChecked(Pro::hasFlag(flagsExt, Pro::ExtendedItemFlags::BIG_GUN));
    _twoHandedCheck->setChecked(Pro::hasFlag(flagsExt, Pro::ExtendedItemFlags::TWO_HANDED));
    _canUseCheck->setChecked(Pro::hasFlag(flagsExt, Pro::ExtendedItemFlags::CAN_USE));
    _canUseOnCheck->setChecked(Pro::hasFlag(flagsExt, Pro::ExtendedItemFlags::CAN_USE_ON));
    _canTalkToCheck->setChecked(Pro::hasFlag(flagsExt, Pro::ExtendedItemFlags::CAN_TALK_TO));
    _canPickUpCheck->setChecked(Pro::hasFlag(flagsExt, Pro::ExtendedItemFlags::CAN_PICK_UP));
    _hiddenItemCheck->setChecked(Pro::hasFlag(flagsExt, Pro::ExtendedItemFlags::ITEM_HIDDEN));
}

uint32_t ProCommonFieldsWidget::saveObjectFlags() const {
    uint32_t flags = _originalObjectFlags & ~objectFlagMask();

    if (_flatCheck->isChecked())
        flags = Pro::setFlag(flags, Pro::ProtoFlags::FLAT);
    if (_noBlockCheck->isChecked())
        flags = Pro::setFlag(flags, Pro::ProtoFlags::NO_BLOCK);
    if (_multiHexCheck->isChecked())
        flags = Pro::setFlag(flags, Pro::ProtoFlags::MULTIHEX);
    if (_noHighlightCheck->isChecked())
        flags = Pro::setFlag(flags, Pro::ProtoFlags::NO_HIGHLIGHT);
    if (_transRedCheck->isChecked())
        flags = Pro::setFlag(flags, Pro::ProtoFlags::TRANS_RED);
    if (_transNoneCheck->isChecked())
        flags = Pro::setFlag(flags, Pro::ProtoFlags::TRANS_NONE);
    if (_transWallCheck->isChecked())
        flags = Pro::setFlag(flags, Pro::ProtoFlags::TRANS_WALL);
    if (_transGlassCheck->isChecked())
        flags = Pro::setFlag(flags, Pro::ProtoFlags::TRANS_GLASS);
    if (_transSteamCheck->isChecked())
        flags = Pro::setFlag(flags, Pro::ProtoFlags::TRANS_STEAM);
    if (_transEnergyCheck->isChecked())
        flags = Pro::setFlag(flags, Pro::ProtoFlags::TRANS_ENERGY);
    if (_wallTransEndCheck->isChecked())
        flags = Pro::setFlag(flags, Pro::ProtoFlags::WALL_TRANS_END);
    if (_lightThruCheck->isChecked())
        flags = Pro::setFlag(flags, Pro::ProtoFlags::LIGHT_THRU);
    if (_shootThruCheck->isChecked())
        flags = Pro::setFlag(flags, Pro::ProtoFlags::SHOOT_THRU);

    return flags;
}

uint32_t ProCommonFieldsWidget::saveExtendedFlags() const {
    uint32_t flags = _originalExtendedFlags & ~itemExtendedFlagMask();
    flags = Pro::setAnimationPrimary(flags, _animationPrimaryEdit->value());
    flags = Pro::setAnimationSecondary(flags, _animationSecondaryEdit->value());
    if (_bigGunCheck->isChecked())
        flags = Pro::setFlag(flags, Pro::ExtendedItemFlags::BIG_GUN);
    if (_twoHandedCheck->isChecked())
        flags = Pro::setFlag(flags, Pro::ExtendedItemFlags::TWO_HANDED);
    if (_canUseCheck->isChecked())
        flags = Pro::setFlag(flags, Pro::ExtendedItemFlags::CAN_USE);
    if (_canUseOnCheck->isChecked())
        flags = Pro::setFlag(flags, Pro::ExtendedItemFlags::CAN_USE_ON);
    if (_canTalkToCheck->isChecked())
        flags = Pro::setFlag(flags, Pro::ExtendedItemFlags::CAN_TALK_TO);
    if (_canPickUpCheck->isChecked())
        flags = Pro::setFlag(flags, Pro::ExtendedItemFlags::CAN_PICK_UP);
    if (_hiddenItemCheck->isChecked())
        flags = Pro::setFlag(flags, Pro::ExtendedItemFlags::ITEM_HIDDEN);
    return flags;
}

QSpinBox* ProCommonFieldsWidget::createSpinBox(int min, int max, const QString& tooltip) {
    auto spinBox = new QSpinBox(this);
    spinBox->setRange(min, max);
    if (!tooltip.isEmpty()) {
        spinBox->setToolTip(tooltip);
    }
    return spinBox;
}

QComboBox* ProCommonFieldsWidget::createMaterialComboBox(const QString& tooltip) {
    auto comboBox = new QComboBox(this);
    const QStringList materials = game::enums::materialTypes(_resources);
    for (int i = 0; i < materials.size(); ++i)
        comboBox->addItem(materials[i], static_cast<uint32_t>(i));
    if (!tooltip.isEmpty()) {
        comboBox->setToolTip(tooltip);
    }
    return comboBox;
}

void ProCommonFieldsWidget::connectSpinBox(QSpinBox* spinBox) {
    connect(spinBox, QOverload<int>::of(&QSpinBox::valueChanged),
        this, &ProCommonFieldsWidget::onFieldChanged);
}

void ProCommonFieldsWidget::connectComboBox(QComboBox* comboBox) {
    connect(comboBox, QOverload<int>::of(&QComboBox::currentIndexChanged),
        this, &ProCommonFieldsWidget::onFieldChanged);
}

void ProCommonFieldsWidget::connectCheckBox(QCheckBox* checkBox) {
    connect(checkBox, &QCheckBox::toggled,
        this, &ProCommonFieldsWidget::onObjectFlagChanged);
}

void ProCommonFieldsWidget::onFieldChanged() {
    Q_EMIT fieldChanged();
}

void ProCommonFieldsWidget::onObjectFlagChanged() {
    Q_EMIT fieldChanged();
}

} // namespace geck
