#include "ProSceneryWidget.h"

#include "ui/theme/ThemeManager.h"

#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QRegularExpression>
#include <QRegularExpressionValidator>
#include <QVBoxLayout>
#include <climits>

namespace geck {

namespace {

constexpr int MAX_SOUND_ID = 255;

QString hexWord(uint32_t value) {
    return QStringLiteral("%1").arg(value, 8, 16, QLatin1Char('0')).toUpper();
}

bool parseHexWord(const QLineEdit* edit, uint32_t& value) {
    if (!edit) {
        return false;
    }
    static const QRegularExpression pattern(QStringLiteral("^[0-9A-Fa-f]{1,8}$"));
    const QString text = edit->text().trimmed();
    if (!pattern.match(text).hasMatch()) {
        return false;
    }
    bool ok = false;
    const uint parsed = text.toUInt(&ok, 16);
    if (!ok) {
        return false;
    }
    value = parsed;
    return true;
}

uint32_t signedSpinValue(const QSpinBox* spin) {
    return static_cast<uint32_t>(static_cast<int32_t>(spin ? spin->value() : 0));
}

void setSignedSpinValue(QSpinBox* spin, uint32_t value) {
    if (spin) {
        spin->setValue(static_cast<int32_t>(value));
    }
}

void configureSignedSpin(QSpinBox* spin, const QString& objectName) {
    if (!spin) {
        return;
    }
    spin->setRange(INT_MIN, INT_MAX);
    spin->setObjectName(objectName);
}

QLineEdit* createHexEdit(QWidget* parent, const QString& objectName, const QString& tooltip) {
    auto* edit = new QLineEdit(parent);
    edit->setObjectName(objectName);
    edit->setMaxLength(8);
    edit->setValidator(new QRegularExpressionValidator(
        QRegularExpression(QStringLiteral("[0-9A-Fa-f]{0,8}")), edit));
    edit->setToolTip(tooltip);
    return edit;
}

} // namespace

ProSceneryWidget::ProSceneryWidget(resource::GameResources& resources, QWidget* parent)
    : ProTabWidget(resources, parent)
    , _materialIdCombo(nullptr)
    , _soundIdEdit(nullptr)
    , _typeCombo(nullptr)
    , _scriptSidEdit(nullptr)
    , _extendedFlagsEdit(nullptr)
    , _doorGroup(nullptr)
    , _stairsGroup(nullptr)
    , _elevatorGroup(nullptr)
    , _ladderGroup(nullptr)
    , _genericGroup(nullptr)
    , _doorOpenFlagsEdit(nullptr)
    , _doorKeyCodeEdit(nullptr)
    , _stairsDestBuiltTileEdit(nullptr)
    , _stairsDestinationMapEdit(nullptr)
    , _elevatorTypeEdit(nullptr)
    , _elevatorLevelEdit(nullptr)
    , _ladderDestBuiltTileEdit(nullptr)
    , _genericFlagsEdit(nullptr)
    , _loading(false)
    , _loadedSubtypeId(static_cast<uint32_t>(Pro::SCENERY_TYPE::GENERIC))
    , _loadedMaterialId(static_cast<uint32_t>(-1)) {
    setupUI();
}

void ProSceneryWidget::setupUI() {
    auto* columnsLayout = new QHBoxLayout();
    auto* leftColumnLayout = new QVBoxLayout();
    auto* rightColumnLayout = new QVBoxLayout();
    columnsLayout->addLayout(leftColumnLayout, 1);
    columnsLayout->addLayout(rightColumnLayout, 1);
    _mainLayout->addLayout(columnsLayout);

    _doorGroup = createStandardGroupBox("Door Properties");
    _stairsGroup = createStandardGroupBox("Stairs Properties");
    _elevatorGroup = createStandardGroupBox("Elevator Properties");
    _ladderGroup = createStandardGroupBox("Ladder Properties");
    _genericGroup = createStandardGroupBox("Generic Properties");

    auto* basicGroup = createStandardGroupBox("Basic Properties");
    basicGroup->setStyleSheet(ui::theme::styles::boldGroupBox());
    auto* basicLayout = createStandardFormLayout();
    addLayoutToGroupBox(basicGroup, basicLayout);

    _materialIdCombo = createMaterialComboBox("FISSION scenery material enum from proto.msg");
    _materialIdCombo->setObjectName(QStringLiteral("sceneryMaterialCombo"));
    basicLayout->addRow("Material:", _materialIdCombo);

    _soundIdEdit = createSpinBox(0, MAX_SOUND_ID,
        "Raw FISSION scenery soundId byte. New scenery defaults to ASCII '0' (48).");
    _soundIdEdit->setObjectName(QStringLiteral("scenerySoundIdEdit"));
    basicLayout->addRow("Sound ID:", _soundIdEdit);

    _typeCombo = createComboBox(game::enums::sceneryTypes(_resources), "FISSION scenery subtype");
    _typeCombo->setObjectName(QStringLiteral("sceneryTypeCombo"));
    basicLayout->addRow("Type:", _typeCombo);
    connect(_typeCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
        [this](int) { onSceneryTypeChanged(); });

    _scriptSidEdit = createSpinBox(INT_MIN, INT_MAX,
        "FISSION signed script program index. -1 means no script.");
    _scriptSidEdit->setObjectName(QStringLiteral("sceneryScriptSidEdit"));
    basicLayout->addRow("Script SID:", _scriptSidEdit);

    _extendedFlagsEdit = createHexEdit(basicGroup, QStringLiteral("sceneryExtendedFlagsEdit"),
        "Raw FISSION SceneryProto.extendedFlags word. Known bits include 0x00000001 "
        "(ground magic-hands animation), 0x00000800 (can use), 0x00002000 (look), "
        "0x08000000 (hidden), and 0x10000000-0x80000000 (corner orientation). "
        "Unknown bits are preserved.");
    basicLayout->addRow("Extended Flags (hex):", _extendedFlagsEdit);
    connect(_extendedFlagsEdit, &QLineEdit::textChanged, this, &ProSceneryWidget::onFieldChanged);

    leftColumnLayout->addWidget(basicGroup);
    leftColumnLayout->addStretch();

    auto* doorLayout = createStandardFormLayout();
    addLayoutToGroupBox(_doorGroup, doorLayout);
    _doorGroup->setStyleSheet(ui::theme::styles::boldGroupBox());

    _doorOpenFlagsEdit = createSpinBox(INT_MIN, INT_MAX,
        "Raw signed FISSION SceneryProtoDoorData.openFlags value.");
    configureSignedSpin(_doorOpenFlagsEdit, QStringLiteral("sceneryDoorOpenFlagsEdit"));
    doorLayout->addRow("Open Flags:", _doorOpenFlagsEdit);

    _doorKeyCodeEdit = createSpinBox(INT_MIN, INT_MAX,
        "Raw signed FISSION SceneryProtoDoorData.keyCode value.");
    configureSignedSpin(_doorKeyCodeEdit, QStringLiteral("sceneryDoorKeyCodeEdit"));
    doorLayout->addRow("Key Code:", _doorKeyCodeEdit);

    auto* stairsLayout = createStandardFormLayout();
    addLayoutToGroupBox(_stairsGroup, stairsLayout);
    _stairsGroup->setStyleSheet(ui::theme::styles::boldGroupBox());

    _stairsDestBuiltTileEdit = createSpinBox(INT_MIN, INT_MAX,
        "FISSION packed built-tile destination (tile, elevation, and rotation). -1 means unset.");
    configureSignedSpin(_stairsDestBuiltTileEdit, QStringLiteral("sceneryStairsDestinationBuiltTileEdit"));
    stairsLayout->addRow("Destination Built Tile:", _stairsDestBuiltTileEdit);

    _stairsDestinationMapEdit = createSpinBox(INT_MIN, INT_MAX,
        "FISSION destination map ID. -1 means unset.");
    configureSignedSpin(_stairsDestinationMapEdit, QStringLiteral("sceneryStairsDestinationMapEdit"));
    stairsLayout->addRow("Destination Map:", _stairsDestinationMapEdit);

    auto* elevatorLayout = createStandardFormLayout();
    addLayoutToGroupBox(_elevatorGroup, elevatorLayout);
    _elevatorGroup->setStyleSheet(ui::theme::styles::boldGroupBox());

    _elevatorTypeEdit = createSpinBox(INT_MIN, INT_MAX, "Raw FISSION elevator type. -1 is the default unset value.");
    configureSignedSpin(_elevatorTypeEdit, QStringLiteral("sceneryElevatorTypeEdit"));
    elevatorLayout->addRow("Elevator Type:", _elevatorTypeEdit);

    _elevatorLevelEdit = createSpinBox(INT_MIN, INT_MAX, "Raw FISSION elevator level. -1 is the default unset value.");
    configureSignedSpin(_elevatorLevelEdit, QStringLiteral("sceneryElevatorLevelEdit"));
    elevatorLayout->addRow("Elevator Level:", _elevatorLevelEdit);

    auto* ladderLayout = createStandardFormLayout();
    addLayoutToGroupBox(_ladderGroup, ladderLayout);
    _ladderGroup->setStyleSheet(ui::theme::styles::boldGroupBox());

    _ladderDestBuiltTileEdit = createSpinBox(INT_MIN, INT_MAX,
        "FISSION packed destination built-tile value. The destination map belongs to map-object instance data.");
    configureSignedSpin(_ladderDestBuiltTileEdit, QStringLiteral("sceneryLadderDestinationBuiltTileEdit"));
    ladderLayout->addRow("Destination Built Tile:", _ladderDestBuiltTileEdit);

    auto* genericLayout = createStandardFormLayout();
    addLayoutToGroupBox(_genericGroup, genericLayout);
    _genericGroup->setStyleSheet(ui::theme::styles::boldGroupBox());

    _genericFlagsEdit = createHexEdit(_genericGroup, QStringLiteral("sceneryGenericFlagsEdit"),
        "Raw FISSION SceneryProtoGenericData.genericFlags word. FISSION checks bit 0x04 "
        "to determine whether generic scenery can be opened. Other bits are preserved as raw data.");
    genericLayout->addRow("Generic Flags (hex):", _genericFlagsEdit);
    connect(_genericFlagsEdit, &QLineEdit::textChanged, this, &ProSceneryWidget::onFieldChanged);

    rightColumnLayout->addWidget(_doorGroup);
    rightColumnLayout->addWidget(_stairsGroup);
    rightColumnLayout->addWidget(_elevatorGroup);
    rightColumnLayout->addWidget(_ladderGroup);
    rightColumnLayout->addWidget(_genericGroup);
    rightColumnLayout->addStretch();

    updateTypeSpecificGroups();
}

void ProSceneryWidget::loadFromPro(const std::shared_ptr<Pro>& pro) {
    if (!pro || !canHandle(pro)) {
        return;
    }

    _loading = true;
    _loadedSubtypeId = pro->objectSubtypeId();
    _loadedMaterialId = pro->sceneryData.materialId;

    setComboIndexSafe(_materialIdCombo, pro->sceneryData.materialId);
    _soundIdEdit->setValue(static_cast<int>(pro->sceneryData.soundId));
    setComboIndexSafe(_typeCombo, _loadedSubtypeId);
    _scriptSidEdit->setValue(static_cast<int32_t>(pro->commonItemData.SID));
    _extendedFlagsEdit->setText(hexWord(pro->commonItemData.flagsExt));

    const auto sceneryType = currentSceneryType();
    switch (sceneryType) {
        case Pro::SCENERY_TYPE::DOOR:
            setSignedSpinValue(_doorOpenFlagsEdit, pro->sceneryData.doorData.openFlags);
            setSignedSpinValue(_doorKeyCodeEdit, pro->sceneryData.doorData.keyCode);
            break;
        case Pro::SCENERY_TYPE::STAIRS:
            setSignedSpinValue(_stairsDestBuiltTileEdit, pro->sceneryData.stairsData.destinationBuiltTile);
            setSignedSpinValue(_stairsDestinationMapEdit, pro->sceneryData.stairsData.destinationMap);
            break;
        case Pro::SCENERY_TYPE::ELEVATOR:
            setSignedSpinValue(_elevatorTypeEdit, pro->sceneryData.elevatorData.type);
            setSignedSpinValue(_elevatorLevelEdit, pro->sceneryData.elevatorData.level);
            break;
        case Pro::SCENERY_TYPE::LADDER_UP:
        case Pro::SCENERY_TYPE::LADDER_DOWN:
            setSignedSpinValue(_ladderDestBuiltTileEdit, pro->sceneryData.ladderData.destinationBuiltTile);
            break;
        case Pro::SCENERY_TYPE::GENERIC:
            _genericFlagsEdit->setText(hexWord(pro->sceneryData.genericData.genericFlags));
            break;
        default:
            break;
    }

    updateTypeSpecificGroups();
    _loading = false;
}

void ProSceneryWidget::saveToPro(std::shared_ptr<Pro>& pro) {
    if (!pro || !canHandle(pro)) {
        return;
    }

    pro->sceneryData.materialId = static_cast<uint32_t>(getComboValue(
        _materialIdCombo, static_cast<int32_t>(_loadedMaterialId)));
    pro->sceneryData.soundId = static_cast<uint8_t>(_soundIdEdit->value());
    pro->commonItemData.SID = static_cast<uint32_t>(static_cast<int32_t>(_scriptSidEdit->value()));

    uint32_t extendedFlags = 0;
    if (parseHexWord(_extendedFlagsEdit, extendedFlags)) {
        pro->commonItemData.flagsExt = extendedFlags;
    }

    const int subtypeValue = currentSceneryTypeValue();
    pro->setObjectSubtypeId(static_cast<unsigned int>(subtypeValue));

    switch (static_cast<Pro::SCENERY_TYPE>(subtypeValue)) {
        case Pro::SCENERY_TYPE::DOOR:
            pro->sceneryData.doorData.openFlags = signedSpinValue(_doorOpenFlagsEdit);
            pro->sceneryData.doorData.keyCode = signedSpinValue(_doorKeyCodeEdit);
            break;
        case Pro::SCENERY_TYPE::STAIRS:
            pro->sceneryData.stairsData.destinationBuiltTile = signedSpinValue(_stairsDestBuiltTileEdit);
            pro->sceneryData.stairsData.destinationMap = signedSpinValue(_stairsDestinationMapEdit);
            break;
        case Pro::SCENERY_TYPE::ELEVATOR:
            pro->sceneryData.elevatorData.type = signedSpinValue(_elevatorTypeEdit);
            pro->sceneryData.elevatorData.level = signedSpinValue(_elevatorLevelEdit);
            break;
        case Pro::SCENERY_TYPE::LADDER_UP:
        case Pro::SCENERY_TYPE::LADDER_DOWN:
            pro->sceneryData.ladderData.destinationBuiltTile = signedSpinValue(_ladderDestBuiltTileEdit);
            break;
        case Pro::SCENERY_TYPE::GENERIC: {
            uint32_t genericFlags = 0;
            if (parseHexWord(_genericFlagsEdit, genericFlags)) {
                pro->sceneryData.genericData.genericFlags = genericFlags;
            }
            break;
        }
        default:
            break;
    }
}

bool ProSceneryWidget::canHandle(const std::shared_ptr<Pro>& pro) const {
    return pro && pro->type() == Pro::OBJECT_TYPE::SCENERY;
}

QString ProSceneryWidget::getTabLabel() const {
    return "Scenery";
}

bool ProSceneryWidget::hasValidFlags() const {
    uint32_t ignored = 0;
    if (!parseHexWord(_extendedFlagsEdit, ignored)) {
        return false;
    }
    return currentSceneryType() != Pro::SCENERY_TYPE::GENERIC
        || parseHexWord(_genericFlagsEdit, ignored);
}

void ProSceneryWidget::updateTypeSpecificGroups() {
    const int typeValue = currentSceneryTypeValue();
    const auto sceneryType = static_cast<Pro::SCENERY_TYPE>(typeValue);
    if (_doorGroup) {
        _doorGroup->setVisible(sceneryType == Pro::SCENERY_TYPE::DOOR);
    }
    if (_stairsGroup) {
        _stairsGroup->setVisible(sceneryType == Pro::SCENERY_TYPE::STAIRS);
    }
    if (_elevatorGroup) {
        _elevatorGroup->setVisible(sceneryType == Pro::SCENERY_TYPE::ELEVATOR);
    }
    const bool isLadder = sceneryType == Pro::SCENERY_TYPE::LADDER_UP
        || sceneryType == Pro::SCENERY_TYPE::LADDER_DOWN;
    if (_ladderGroup) {
        _ladderGroup->setVisible(isLadder);
    }
    if (_genericGroup) {
        _genericGroup->setVisible(sceneryType == Pro::SCENERY_TYPE::GENERIC);
    }
}

void ProSceneryWidget::onSceneryTypeChanged() {
    updateTypeSpecificGroups();
    if (_loading) {
        return;
    }

    // FISSION proto_scenery_subdata_init() uses these defaults when a new
    // scenery subtype is selected. Existing unrecognized flag bits survive.
    switch (currentSceneryType()) {
        case Pro::SCENERY_TYPE::DOOR:
            _doorOpenFlagsEdit->setValue(0);
            _doorKeyCodeEdit->setValue(0);
            break;
        case Pro::SCENERY_TYPE::STAIRS:
            _stairsDestBuiltTileEdit->setValue(-1);
            _stairsDestinationMapEdit->setValue(-1);
            break;
        case Pro::SCENERY_TYPE::ELEVATOR:
            _elevatorTypeEdit->setValue(-1);
            _elevatorLevelEdit->setValue(-1);
            break;
        case Pro::SCENERY_TYPE::LADDER_UP:
        case Pro::SCENERY_TYPE::LADDER_DOWN:
            _ladderDestBuiltTileEdit->setValue(-1);
            break;
        case Pro::SCENERY_TYPE::GENERIC:
            _genericFlagsEdit->setText(QStringLiteral("00000000"));
            break;
        default:
            break;
    }

    const bool hasCanUse = currentSceneryType() != Pro::SCENERY_TYPE::GENERIC
        && currentSceneryTypeValue() >= static_cast<int>(Pro::SCENERY_TYPE::DOOR)
        && currentSceneryTypeValue() <= static_cast<int>(Pro::SCENERY_TYPE::LADDER_DOWN);
    if (hasCanUse) {
        uint32_t flags = 0;
        if (!parseHexWord(_extendedFlagsEdit, flags)) {
            flags = 0;
        }
        flags |= static_cast<uint32_t>(Pro::ExtendedSceneryFlags::CAN_USE);
        _extendedFlagsEdit->setText(hexWord(flags));
    }
}

int ProSceneryWidget::currentSceneryTypeValue() const {
    return getComboValue(_typeCombo, static_cast<int>(_loadedSubtypeId));
}

Pro::SCENERY_TYPE ProSceneryWidget::currentSceneryType() const {
    return static_cast<Pro::SCENERY_TYPE>(currentSceneryTypeValue());
}

} // namespace geck
