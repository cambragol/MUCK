#include "ProCritterWidget.h"

#include "resource/AiTxtLoader.h"
#include "resource/GameResources.h"
#include "ui/theme/ThemeManager.h"

#include <QFormLayout>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QRegularExpressionValidator>
#include <QTabWidget>
#include <QVBoxLayout>
#include <spdlog/spdlog.h>

#include <algorithm>
#include <array>
#include <climits>
#include <exception>
#include <filesystem>

namespace geck {

namespace {

constexpr int NumSpecialStats = 7;
constexpr int NumSkills = 18;
constexpr int NumDamageTypes = 7;
constexpr int NumDamageTypesWithRadiation = 9;
constexpr int NumBonusStats = 35;
constexpr int MinSpecialStat = 1;
constexpr int MaxSpecialStat = 10;
constexpr int MaxSkillPercent = 300;
constexpr uint32_t CritterKnownFlags =
    static_cast<uint32_t>(Pro::CritterFlags::CRITTER_BARTER)
    | static_cast<uint32_t>(Pro::CritterFlags::CRITTER_NO_STEAL)
    | static_cast<uint32_t>(Pro::CritterFlags::CRITTER_NO_DROP)
    | static_cast<uint32_t>(Pro::CritterFlags::CRITTER_NO_LIMBS)
    | static_cast<uint32_t>(Pro::CritterFlags::CRITTER_NO_AGE)
    | static_cast<uint32_t>(Pro::CritterFlags::CRITTER_NO_HEAL)
    | static_cast<uint32_t>(Pro::CritterFlags::CRITTER_INVULNERABLE)
    | static_cast<uint32_t>(Pro::CritterFlags::CRITTER_FLAT)
    | static_cast<uint32_t>(Pro::CritterFlags::CRITTER_SPECIAL_DEATH)
    | static_cast<uint32_t>(Pro::CritterFlags::CRITTER_LONG_LIMBS)
    | static_cast<uint32_t>(Pro::CritterFlags::CRITTER_NO_KNOCKBACK);

void setSpinBoxValuePreserving(QSpinBox* edit, int32_t value)
{
    if (edit == nullptr) {
        return;
    }
    edit->setRange(std::min(edit->minimum(), value), std::max(edit->maximum(), value));
    edit->setValue(value);
}

std::array<int32_t, NumBonusStats> bonusStatsInFissionOrder(const Pro::CritterData& data)
{
    std::array<int32_t, NumBonusStats> values{};
    std::size_t index = 0;
    for (const auto value : data.bonusSpecialStats) values[index++] = value;
    for (const auto value : {
             data.bonusHealthPoints, data.bonusActionPoints, data.bonusArmorClass,
             data.bonusUnarmedDamage, data.bonusMeleeDamage, data.bonusCarryWeight,
             data.bonusSequence, data.bonusHealingRate, data.bonusCriticalChance,
             data.bonusBetterCriticals }) {
        values[index++] = value;
    }
    for (const auto value : data.bonusDamageThreshold) values[index++] = value;
    for (const auto value : data.bonusDamageResistance) values[index++] = value;
    values[index++] = data.bonusAge;
    values[index++] = data.bonusGender;
    return values;
}

void storeBonusStatsInFissionOrder(Pro::CritterData& data, const std::array<int32_t, NumBonusStats>& values)
{
    std::size_t index = 0;
    for (auto& value : data.bonusSpecialStats) value = values[index++];
    data.bonusHealthPoints = values[index++];
    data.bonusActionPoints = values[index++];
    data.bonusArmorClass = values[index++];
    data.bonusUnarmedDamage = values[index++];
    data.bonusMeleeDamage = values[index++];
    data.bonusCarryWeight = values[index++];
    data.bonusSequence = values[index++];
    data.bonusHealingRate = values[index++];
    data.bonusCriticalChance = values[index++];
    data.bonusBetterCriticals = values[index++];
    for (auto& value : data.bonusDamageThreshold) value = values[index++];
    for (auto& value : data.bonusDamageResistance) value = values[index++];
    data.bonusAge = values[index++];
    data.bonusGender = values[index++];
}

} // namespace

ProCritterWidget::ProCritterWidget(resource::GameResources& resources, QWidget* parent)
    : ProTabWidget(resources, parent)
    , _headFidLabel(nullptr)
    , _headFidSelectorButton(nullptr)
    , _headFid(-1)
    , _aiPacketEdit(nullptr)
    , _aiPacketNameLabel(nullptr)
    , _teamNumberEdit(nullptr)
    , _barterCheck(nullptr)
    , _noStealCheck(nullptr)
    , _noDropCheck(nullptr)
    , _noLimbsCheck(nullptr)
    , _noAgeCheck(nullptr)
    , _noHealCheck(nullptr)
    , _invulnerableCheck(nullptr)
    , _noFlattenCheck(nullptr)
    , _specialDeathCheck(nullptr)
    , _longLimbsCheck(nullptr)
    , _noKnockbackCheck(nullptr)
    , _maxHitPointsEdit(nullptr)
    , _actionPointsEdit(nullptr)
    , _armorClassEdit(nullptr)
    , _unarmedDamageEdit(nullptr)
    , _meleeDamageEdit(nullptr)
    , _carryWeightMaxEdit(nullptr)
    , _sequenceEdit(nullptr)
    , _healingRateEdit(nullptr)
    , _criticalChanceEdit(nullptr)
    , _betterCriticalsEdit(nullptr)
    , _ageEdit(nullptr)
    , _genderCombo(nullptr)
    , _bodyTypeCombo(nullptr)
    , _experienceEdit(nullptr)
    , _killTypeCombo(nullptr)
    , _damageTypeCombo(nullptr)
    , _extendedFlagsEdit(nullptr) {
    for (auto& widget : _specialStatEdits) widget = nullptr;
    for (auto& widget : _skillEdits) widget = nullptr;
    for (auto& widget : _damageThresholdEdits) widget = nullptr;
    for (auto& widget : _damageResistEdits) widget = nullptr;
    for (auto& widget : _bonusStatEdits) widget = nullptr;

    _aiTxt = resource::loadAiTxt(_resources);
    setupUI();
}

void ProCritterWidget::setupUI()
{
    auto* critterTabs = new QTabWidget();
    critterTabs->setTabPosition(QTabWidget::North);
    setupStatsTab(critterTabs);
    setupBonusTab(critterTabs);
    setupDefenceTab(critterTabs);
    setupGeneralTab(critterTabs);
    _mainLayout->addWidget(critterTabs);
}

void ProCritterWidget::setupStatsTab(QTabWidget* parentTabs)
{
    auto* statsTab = new QWidget();
    auto* mainLayout = new QVBoxLayout(statsTab);
    mainLayout->setContentsMargins(ui::constants::GROUP_MARGIN, ui::constants::GROUP_MARGIN,
        ui::constants::GROUP_MARGIN, ui::constants::GROUP_MARGIN);
    mainLayout->setSpacing(ui::constants::SPACING_FORM);

    auto* topLayout = new QHBoxLayout();
    topLayout->setSpacing(ui::constants::SPACING_COLUMNS);

    auto* specialGroup = createStandardGroupBox("SPECIAL Stats");
    auto* specialLayout = new QGridLayout();
    specialLayout->setContentsMargins(0, 0, 0, 0);
    specialLayout->setSpacing(ui::constants::SPACING_TIGHT);
    addLayoutToGroupBox(specialGroup, specialLayout);
    specialGroup->setStyleSheet(ui::theme::styles::boldGroupBox());

    const char* specialNames[] = { "STR", "PER", "END", "CHR", "INT", "AGL", "LCK" };
    for (int i = 0; i < NumSpecialStats; ++i) {
        _specialStatEdits[i] = createSpinBox(MinSpecialStat, MaxSpecialStat,
            QString("Base %1 stat").arg(specialNames[i]));
        auto* label = new QLabel(specialNames[i]);
        label->setFixedWidth(ui::constants::sizes::LABEL_FRAME);
        specialLayout->addWidget(label, i / 4, (i % 4) * 2);
        specialLayout->addWidget(_specialStatEdits[i], i / 4, (i % 4) * 2 + 1);
    }

    auto* skillsGroup = createStandardGroupBox("Skills");
    auto* skillsLayout = new QGridLayout();
    skillsLayout->setContentsMargins(0, 0, 0, 0);
    skillsLayout->setSpacing(ui::constants::SPACING_TIGHT);
    addLayoutToGroupBox(skillsGroup, skillsLayout);
    skillsGroup->setStyleSheet(ui::theme::styles::boldGroupBox());

    const auto addSkillsHeader = [&](int column, const QString& skillTitle, const QString& valueTitle) {
        auto* skillHeader = new QLabel(skillTitle);
        skillHeader->setStyleSheet(ui::theme::styles::boldLabel());
        skillsLayout->addWidget(skillHeader, 0, column);
        auto* valueHeader = new QLabel(valueTitle);
        valueHeader->setStyleSheet(ui::theme::styles::boldLabel());
        valueHeader->setAlignment(Qt::AlignCenter);
        skillsLayout->addWidget(valueHeader, 0, column + 1);
    };
    addSkillsHeader(0, "Skill", "Value (%)");
    addSkillsHeader(2, "Skill", "Value (%)");
    addSkillsHeader(4, "Skill", "Value (%)");

    const char* skillNames[] = {
        "Small Guns", "Big Guns", "Energy Weapons", "Unarmed", "Melee Weapons", "Throwing",
        "First Aid", "Doctor", "Sneak", "Lockpick", "Steal", "Traps",
        "Science", "Repair", "Speech", "Barter", "Gambling", "Outdoorsman"
    };
    for (int i = 0; i < NumSkills; ++i) {
        const int column = i / 6;
        const int row = (i % 6) + 1;
        auto* label = new QLabel(QString::fromLatin1(skillNames[i]) + ":");
        label->setFixedWidth(ui::constants::sizes::WIDTH_LABEL_SKILL);
        skillsLayout->addWidget(label, row, column * 2);
        _skillEdits[i] = createSpinBox(0, MaxSkillPercent,
            QString("%1 skill percentage").arg(skillNames[i]));
        _skillEdits[i]->setFixedWidth(ui::constants::sizes::WIDTH_INPUT_MEDIUM);
        skillsLayout->addWidget(_skillEdits[i], row, column * 2 + 1);
    }

    topLayout->addWidget(specialGroup);
    topLayout->addWidget(skillsGroup, 1);
    mainLayout->addLayout(topLayout);

    auto* combatGroup = createStandardGroupBox("Combat Stats");
    combatGroup->setStyleSheet(ui::theme::styles::boldGroupBox());
    auto* combatLayout = createStandardFormLayout();
    addLayoutToGroupBox(combatGroup, combatLayout);

    _maxHitPointsEdit = createSpinBox(0, 999, "Maximum hit points (FISSION STAT_MAXIMUM_HIT_POINTS)");
    combatLayout->addRow("Max HP:", _maxHitPointsEdit);
    _actionPointsEdit = createSpinBox(0, 99, "Action points per turn; FISSION initializes this to zero");
    combatLayout->addRow("Action Points:", _actionPointsEdit);
    _armorClassEdit = createSpinBox(0, 999, "Base armor class");
    combatLayout->addRow("Armor Class:", _armorClassEdit);
    _unarmedDamageEdit = createSpinBox(0, INT_MAX, "Base unarmed damage (FISSION stat index 10)");
    _unarmedDamageEdit->setObjectName(QStringLiteral("critterBaseUnarmedDamage"));
    combatLayout->addRow("Unarmed Damage:", _unarmedDamageEdit);
    _meleeDamageEdit = createSpinBox(0, 500, "Melee damage bonus");
    combatLayout->addRow("Melee Damage:", _meleeDamageEdit);
    _carryWeightMaxEdit = createSpinBox(0, 999, "Maximum carry weight");
    combatLayout->addRow("Carry Weight:", _carryWeightMaxEdit);
    _sequenceEdit = createSpinBox(0, 60, "Initiative sequence bonus");
    combatLayout->addRow("Sequence:", _sequenceEdit);
    _healingRateEdit = createSpinBox(0, 30, "Healing rate bonus");
    combatLayout->addRow("Healing Rate:", _healingRateEdit);
    _criticalChanceEdit = createSpinBox(0, 100, "Critical hit chance bonus");
    combatLayout->addRow("Critical Chance:", _criticalChanceEdit);
    _betterCriticalsEdit = createSpinBox(-60, 100, "Better criticals bonus");
    combatLayout->addRow("Better Criticals:", _betterCriticalsEdit);

    mainLayout->addWidget(combatGroup);
    mainLayout->addStretch();
    parentTabs->addTab(statsTab, "Stats");
}

void ProCritterWidget::setupBonusTab(QTabWidget* parentTabs)
{
    auto* bonusTab = new QWidget();
    auto* mainLayout = new QVBoxLayout(bonusTab);
    mainLayout->setContentsMargins(ui::constants::GROUP_MARGIN, ui::constants::GROUP_MARGIN,
        ui::constants::GROUP_MARGIN, ui::constants::GROUP_MARGIN);
    mainLayout->setSpacing(ui::constants::SPACING_FORM);

    auto* explanation = new QLabel(
        tr("All 35 FISSION bonus stats are editable in native stat_defs.h order. "
           "Signed values are preserved, including negative modifiers."), bonusTab);
    explanation->setWordWrap(true);
    mainLayout->addWidget(explanation);

    auto* group = createStandardGroupBox("Bonus Stats (35 FISSION fields)");
    group->setStyleSheet(ui::theme::styles::boldGroupBox());
    auto* grid = new QGridLayout();
    grid->setContentsMargins(0, 0, 0, 0);
    grid->setSpacing(ui::constants::SPACING_TIGHT);
    addLayoutToGroupBox(group, grid);

    const std::array<const char*, NumBonusStats> names = {
        "Strength", "Perception", "Endurance", "Charisma", "Intelligence", "Agility", "Luck",
        "Maximum Hit Points", "Maximum Action Points", "Armor Class", "Unarmed Damage", "Melee Damage",
        "Carry Weight", "Sequence", "Healing Rate", "Critical Chance", "Better Criticals",
        "Damage Threshold: Normal", "Damage Threshold: Laser", "Damage Threshold: Fire",
        "Damage Threshold: Plasma", "Damage Threshold: Electrical", "Damage Threshold: EMP",
        "Damage Threshold: Explosion", "Damage Resistance: Normal", "Damage Resistance: Laser",
        "Damage Resistance: Fire", "Damage Resistance: Plasma", "Damage Resistance: Electrical",
        "Damage Resistance: EMP", "Damage Resistance: Explosion", "Radiation Resistance",
        "Poison Resistance", "Age", "Gender"
    };
    const std::array<const char*, NumBonusStats> objectNames = {
        "Strength", "Perception", "Endurance", "Charisma", "Intelligence", "Agility", "Luck",
        "MaximumHitPoints", "MaximumActionPoints", "ArmorClass", "UnarmedDamage", "MeleeDamage",
        "CarryWeight", "Sequence", "HealingRate", "CriticalChance", "BetterCriticals",
        "DamageThresholdNormal", "DamageThresholdLaser", "DamageThresholdFire",
        "DamageThresholdPlasma", "DamageThresholdElectrical", "DamageThresholdEmp",
        "DamageThresholdExplosion", "DamageResistanceNormal", "DamageResistanceLaser",
        "DamageResistanceFire", "DamageResistancePlasma", "DamageResistanceElectrical",
        "DamageResistanceEmp", "DamageResistanceExplosion", "RadiationResistance",
        "PoisonResistance", "Age", "Gender"
    };

    for (int i = 0; i < NumBonusStats; ++i) {
        const int column = i / 12;
        const int row = i % 12;
        auto* label = new QLabel(QString::fromLatin1(names[static_cast<std::size_t>(i)]) + ":");
        _bonusStatEdits[i] = createSpinBox(INT_MIN, INT_MAX,
            QString("Bonus %1 stat modifier").arg(QString::fromLatin1(names[static_cast<std::size_t>(i)])));
        _bonusStatEdits[i]->setObjectName(
            QStringLiteral("critterBonusStat%1").arg(QString::fromLatin1(objectNames[static_cast<std::size_t>(i)])));
        grid->addWidget(label, row, column * 2);
        grid->addWidget(_bonusStatEdits[i], row, column * 2 + 1);
    }

    mainLayout->addWidget(group);
    mainLayout->addStretch();
    parentTabs->addTab(bonusTab, "Bonuses");
}

void ProCritterWidget::setupDefenceTab(QTabWidget* parentTabs)
{
    auto* defenceTab = new QWidget();
    auto* mainLayout = new QVBoxLayout(defenceTab);
    mainLayout->setContentsMargins(ui::constants::GROUP_MARGIN, ui::constants::GROUP_MARGIN,
        ui::constants::GROUP_MARGIN, ui::constants::GROUP_MARGIN);
    mainLayout->setSpacing(ui::constants::SPACING_FORM);

    auto* group = createStandardGroupBox("Damage Protection");
    group->setStyleSheet(ui::theme::styles::boldGroupBox());
    auto* grid = new QGridLayout();
    grid->setContentsMargins(0, 0, 0, 0);
    grid->setSpacing(ui::constants::SPACING_GRID);
    addLayoutToGroupBox(group, grid);

    auto* thresholdHeader = new QLabel("Threshold");
    thresholdHeader->setStyleSheet(ui::theme::styles::boldLabel());
    thresholdHeader->setAlignment(Qt::AlignCenter);
    grid->addWidget(thresholdHeader, 0, 1);
    auto* resistanceHeader = new QLabel("Resistance");
    resistanceHeader->setStyleSheet(ui::theme::styles::boldLabel());
    resistanceHeader->setAlignment(Qt::AlignCenter);
    grid->addWidget(resistanceHeader, 0, 2);

    const QStringList damageTypes = game::enums::damageTypes9(_resources);
    for (int i = 0; i < NumDamageTypesWithRadiation; ++i) {
        auto* label = new QLabel(damageTypes.at(i) + ":");
        label->setFixedWidth(ui::constants::sizes::WIDTH_INPUT_MEDIUM);
        grid->addWidget(label, i + 1, 0);
        if (i < NumDamageTypes) {
            _damageThresholdEdits[i] = createSpinBox(0, 100,
                QString("%1 damage threshold").arg(damageTypes.at(i)));
            _damageThresholdEdits[i]->setFixedWidth(ui::constants::sizes::WIDTH_INPUT_MEDIUM);
            grid->addWidget(_damageThresholdEdits[i], i + 1, 1);
        } else {
            auto* placeholder = new QLabel("-");
            placeholder->setAlignment(Qt::AlignCenter);
            placeholder->setStyleSheet(ui::theme::styles::placeholderText());
            placeholder->setFixedWidth(ui::constants::sizes::WIDTH_INPUT_MEDIUM);
            grid->addWidget(placeholder, i + 1, 1);
        }
        _damageResistEdits[i] = createSpinBox(0, (i == 5) ? 100 : (i >= 7 ? 95 : 90),
            QString("%1 damage resistance").arg(damageTypes.at(i)));
        _damageResistEdits[i]->setFixedWidth(ui::constants::sizes::WIDTH_INPUT_MEDIUM);
        grid->addWidget(_damageResistEdits[i], i + 1, 2);
    }

    mainLayout->addWidget(group);
    mainLayout->addStretch();
    parentTabs->addTab(defenceTab, "Defence");
}

void ProCritterWidget::setupGeneralTab(QTabWidget* parentTabs)
{
    auto* generalTab = new QWidget();
    auto* mainLayout = new QVBoxLayout(generalTab);
    mainLayout->setContentsMargins(ui::constants::GROUP_MARGIN, ui::constants::GROUP_MARGIN,
        ui::constants::GROUP_MARGIN, ui::constants::GROUP_MARGIN);
    mainLayout->setSpacing(ui::constants::SPACING_FORM);

    auto* columnsLayout = new QHBoxLayout();
    columnsLayout->setSpacing(ui::constants::SPACING_COLUMNS);
    auto* leftColumn = new QWidget();
    auto* leftLayout = new QVBoxLayout(leftColumn);
    leftLayout->setContentsMargins(0, 0, 0, 0);
    leftLayout->setSpacing(ui::constants::SPACING_NORMAL);

    auto* critterGroup = createStandardGroupBox("Critter Properties");
    critterGroup->setStyleSheet(ui::theme::styles::boldGroupBox());
    auto* critterLayout = createStandardFormLayout();
    addLayoutToGroupBox(critterGroup, critterLayout);

    auto* headFidWidget = new QWidget();
    auto* headFidLayout = new QHBoxLayout(headFidWidget);
    headFidLayout->setContentsMargins(0, 0, 0, 0);
    headFidLayout->setSpacing(ui::constants::SPACING_TIGHT);
    _headFidLabel = new QLabel("No FRM");
    _headFidLabel->setToolTip("FRM filename for critter head appearance");
    _headFidLabel->setStyleSheet(ui::theme::styles::borderedLabel());
    _headFidSelectorButton = new QPushButton("...");
    _headFidSelectorButton->setMaximumWidth(ui::constants::sizes::ICON_BUTTON);
    _headFidSelectorButton->setMaximumHeight(ui::constants::sizes::ICON_BUTTON_HEIGHT);
    _headFidSelectorButton->setToolTip("Browse FRM files for critter head");
    connect(_headFidSelectorButton, &QPushButton::clicked, this, [this]() {
        Q_EMIT fidLabelSelectorRequested(_headFidLabel, &_headFid, HeadFrmObjectType);
    });
    headFidLayout->addWidget(_headFidLabel, 1);
    headFidLayout->addWidget(_headFidSelectorButton);
    critterLayout->addRow("Head FID:", headFidWidget);

    _aiPacketEdit = createSpinBox(0, INT_MAX, "AI packet number for critter behavior");
    _aiPacketNameLabel = new QLabel(this);
    _aiPacketNameLabel->setStyleSheet(ui::theme::styles::smallLabel());
    _aiPacketNameLabel->setToolTip("AI behaviour packet name from the game's ai.txt");
    auto* aiPacketRow = new QWidget(this);
    auto* aiPacketRowLayout = new QHBoxLayout(aiPacketRow);
    aiPacketRowLayout->setContentsMargins(0, 0, 0, 0);
    aiPacketRowLayout->addWidget(_aiPacketEdit);
    aiPacketRowLayout->addWidget(_aiPacketNameLabel, 1);
    critterLayout->addRow("AI Packet:", aiPacketRow);
    connect(_aiPacketEdit, QOverload<int>::of(&QSpinBox::valueChanged), this,
        [this](int) { updateAiPacketNameLabel(); });
    updateAiPacketNameLabel();
    _teamNumberEdit = createSpinBox(0, INT_MAX, "Team number for faction identification");
    critterLayout->addRow("Team Number:", _teamNumberEdit);

    _extendedFlagsEdit = new QLineEdit(this);
    _extendedFlagsEdit->setObjectName(QStringLiteral("critterExtendedFlagsEdit"));
    _extendedFlagsEdit->setMaxLength(8);
    _extendedFlagsEdit->setValidator(new QRegularExpressionValidator(
        QRegularExpression(QStringLiteral("[0-9A-Fa-f]{1,8}")), _extendedFlagsEdit));
    _extendedFlagsEdit->setToolTip(tr("Raw 32-bit FISSION CRITTER extended-flags word. "
        "The full value is preserved without assigning undocumented bit meanings."));
    connect(_extendedFlagsEdit, &QLineEdit::textChanged, this, &ProCritterWidget::onFieldChanged);
    critterLayout->addRow("Extended Flags (hex):", _extendedFlagsEdit);
    leftLayout->addWidget(critterGroup);

    auto* rightColumn = new QWidget();
    auto* rightLayout = new QVBoxLayout(rightColumn);
    rightLayout->setContentsMargins(0, 0, 0, 0);
    rightLayout->setSpacing(ui::constants::SPACING_NORMAL);
    auto* charGroup = createStandardGroupBox("Character Information");
    charGroup->setStyleSheet(ui::theme::styles::boldGroupBox());
    auto* charLayout = createStandardFormLayout();
    addLayoutToGroupBox(charGroup, charLayout);

    _ageEdit = createSpinBox(16, 101, "Critter age (FISSION range 16-101)");
    charLayout->addRow("Age:", _ageEdit);
    _genderCombo = createComboBox(game::enums::critterGenders(), "Critter gender");
    charLayout->addRow("Gender:", _genderCombo);
    _bodyTypeCombo = createComboBox(game::enums::critterBodyTypes(_resources), "Body type for animations");
    charLayout->addRow("Body Type:", _bodyTypeCombo);
    _experienceEdit = createSpinBox(0, INT_MAX, "Experience points for killing this critter");
    charLayout->addRow("Experience:", _experienceEdit);
    _killTypeCombo = createComboBox(game::enums::critterKillTypes(_resources), "FISSION kill type; None is -1");
    charLayout->addRow("Kill Type:", _killTypeCombo);
    _damageTypeCombo = createComboBox(game::enums::damageTypes7(_resources), "FISSION natural/unarmed damage type");
    charLayout->addRow("Damage Type:", _damageTypeCombo);
    rightLayout->addWidget(charGroup);

    columnsLayout->addWidget(leftColumn);
    columnsLayout->addWidget(rightColumn);
    mainLayout->addLayout(columnsLayout);

    auto* flagsGroup = createStandardGroupBox("Critter Flags");
    flagsGroup->setStyleSheet(ui::theme::styles::boldGroupBox());
    auto* flagsLayout = new QGridLayout();
    flagsLayout->setContentsMargins(0, 0, 0, 0);
    flagsLayout->setSpacing(ui::constants::SPACING_TIGHT);
    addLayoutToGroupBox(flagsGroup, flagsLayout);
    auto addFlag = [&](QCheckBox*& check, const char* label, const char* tooltip, int row, int column) {
        check = new QCheckBox(label);
        check->setToolTip(tooltip);
        connectCheckBox(check);
        flagsLayout->addWidget(check, row, column);
    };
    addFlag(_barterCheck, "Can Barter", "Can barter with this critter", 0, 0);
    addFlag(_noStealCheck, "No Steal", "Cannot steal from this critter", 1, 0);
    addFlag(_noDropCheck, "No Drop", "Cannot drop items", 2, 0);
    addFlag(_noLimbsCheck, "No Limbs", "No limb damage", 3, 0);
    addFlag(_noAgeCheck, "No Age", "Does not age", 4, 0);
    addFlag(_noHealCheck, "No Heal", "Cannot heal", 5, 0);
    addFlag(_invulnerableCheck, "Invulnerable", "Cannot be damaged", 0, 1);
    addFlag(_noFlattenCheck, "No Flatten", "Cannot be flattened on death (FISSION CRITTER_FLAT)", 1, 1);
    addFlag(_specialDeathCheck, "Special Death", "Special death animation", 2, 1);
    addFlag(_longLimbsCheck, "Long Limbs", "Has long limbs", 3, 1);
    addFlag(_noKnockbackCheck, "No Knockback", "Cannot be knocked back", 4, 1);
    mainLayout->addWidget(flagsGroup);
    mainLayout->addStretch();
    parentTabs->addTab(generalTab, "General");
}

void ProCritterWidget::loadFromPro(const std::shared_ptr<Pro>& pro)
{
    if (!pro || !canHandle(pro)) return;

    const auto& critterData = pro->critterData;
    _headFid = static_cast<int32_t>(critterData.headFID);
    updateHeadFidLabel();
    setSpinBoxValuePreserving(_aiPacketEdit, static_cast<int32_t>(critterData.aiPacket));
    updateAiPacketNameLabel();
    setSpinBoxValuePreserving(_teamNumberEdit, static_cast<int32_t>(critterData.teamNumber));

    _originalCritterFlags = critterData.flags;
    _barterCheck->setChecked(Pro::hasFlag(critterData.flags, Pro::CritterFlags::CRITTER_BARTER));
    _noStealCheck->setChecked(Pro::hasFlag(critterData.flags, Pro::CritterFlags::CRITTER_NO_STEAL));
    _noDropCheck->setChecked(Pro::hasFlag(critterData.flags, Pro::CritterFlags::CRITTER_NO_DROP));
    _noLimbsCheck->setChecked(Pro::hasFlag(critterData.flags, Pro::CritterFlags::CRITTER_NO_LIMBS));
    _noAgeCheck->setChecked(Pro::hasFlag(critterData.flags, Pro::CritterFlags::CRITTER_NO_AGE));
    _noHealCheck->setChecked(Pro::hasFlag(critterData.flags, Pro::CritterFlags::CRITTER_NO_HEAL));
    _invulnerableCheck->setChecked(Pro::hasFlag(critterData.flags, Pro::CritterFlags::CRITTER_INVULNERABLE));
    _noFlattenCheck->setChecked(Pro::hasFlag(critterData.flags, Pro::CritterFlags::CRITTER_FLAT));
    _specialDeathCheck->setChecked(Pro::hasFlag(critterData.flags, Pro::CritterFlags::CRITTER_SPECIAL_DEATH));
    _longLimbsCheck->setChecked(Pro::hasFlag(critterData.flags, Pro::CritterFlags::CRITTER_LONG_LIMBS));
    _noKnockbackCheck->setChecked(Pro::hasFlag(critterData.flags, Pro::CritterFlags::CRITTER_NO_KNOCKBACK));

    setSpinBoxValuePreserving(_maxHitPointsEdit, critterData.maxHitPoints);
    setSpinBoxValuePreserving(_actionPointsEdit, critterData.actionPoints);
    setSpinBoxValuePreserving(_armorClassEdit, critterData.armorClass);
    setSpinBoxValuePreserving(_unarmedDamageEdit, critterData.unarmedDamage);
    setSpinBoxValuePreserving(_meleeDamageEdit, critterData.meleeDamage);
    setSpinBoxValuePreserving(_carryWeightMaxEdit, critterData.carryWeightMax);
    setSpinBoxValuePreserving(_sequenceEdit, critterData.sequence);
    setSpinBoxValuePreserving(_healingRateEdit, critterData.healingRate);
    setSpinBoxValuePreserving(_criticalChanceEdit, critterData.criticalChance);
    setSpinBoxValuePreserving(_betterCriticalsEdit, critterData.betterCriticals);
    setSpinBoxValuePreserving(_ageEdit, critterData.age);
    setComboIndex(_genderCombo, critterData.gender);
    setComboIndex(_bodyTypeCombo, critterData.bodyType);
    setSpinBoxValuePreserving(_experienceEdit, critterData.experienceForKill);
    setComboIndex(_killTypeCombo, critterData.killType);
    setComboIndex(_damageTypeCombo, critterData.damageType);

    loadIntArrayToWidgets(_specialStatEdits, critterData.specialStats, NumSpecialStats);
    loadIntArrayToWidgets(_damageThresholdEdits, critterData.damageThreshold, NumDamageTypes);
    loadIntArrayToWidgets(_damageResistEdits, critterData.damageResist, NumDamageTypesWithRadiation);
    loadIntArrayToWidgets(_skillEdits, critterData.skills, NumSkills);

    const auto bonusValues = bonusStatsInFissionOrder(critterData);
    for (int i = 0; i < NumBonusStats; ++i) {
        setSpinBoxValuePreserving(_bonusStatEdits[i], bonusValues[static_cast<std::size_t>(i)]);
    }
    _extendedFlagsEdit->setText(QString::number(static_cast<qulonglong>(pro->commonItemData.flagsExt), 16)
        .rightJustified(8, QLatin1Char('0')).toUpper());
}

void ProCritterWidget::saveToPro(std::shared_ptr<Pro>& pro)
{
    if (!pro || !canHandle(pro) || !hasValidExtendedFlags()) return;

    auto& critterData = pro->critterData;
    critterData.headFID = static_cast<uint32_t>(_headFid);
    critterData.aiPacket = static_cast<uint32_t>(_aiPacketEdit->value());
    critterData.teamNumber = static_cast<uint32_t>(_teamNumberEdit->value());
    critterData.flags = currentCritterFlags();

    critterData.maxHitPoints = _maxHitPointsEdit->value();
    critterData.actionPoints = _actionPointsEdit->value();
    critterData.armorClass = _armorClassEdit->value();
    critterData.unarmedDamage = _unarmedDamageEdit->value();
    critterData.meleeDamage = _meleeDamageEdit->value();
    critterData.carryWeightMax = _carryWeightMaxEdit->value();
    critterData.sequence = _sequenceEdit->value();
    critterData.healingRate = _healingRateEdit->value();
    critterData.criticalChance = _criticalChanceEdit->value();
    critterData.betterCriticals = _betterCriticalsEdit->value();
    critterData.age = _ageEdit->value();
    critterData.gender = static_cast<int32_t>(getComboIndex(_genderCombo));
    critterData.bodyType = static_cast<int32_t>(getComboIndex(_bodyTypeCombo));
    critterData.experienceForKill = _experienceEdit->value();
    critterData.killType = static_cast<int32_t>(getComboIndex(_killTypeCombo));
    critterData.damageType = static_cast<int32_t>(getComboIndex(_damageTypeCombo));

    saveWidgetsToIntArray(_specialStatEdits, critterData.specialStats, NumSpecialStats);
    saveWidgetsToIntArray(_damageThresholdEdits, critterData.damageThreshold, NumDamageTypes);
    saveWidgetsToIntArray(_damageResistEdits, critterData.damageResist, NumDamageTypesWithRadiation);
    saveWidgetsToIntArray(_skillEdits, critterData.skills, NumSkills);

    std::array<int32_t, NumBonusStats> bonusValues{};
    for (int i = 0; i < NumBonusStats; ++i) {
        bonusValues[static_cast<std::size_t>(i)] = _bonusStatEdits[i]->value();
    }
    storeBonusStatsInFissionOrder(critterData, bonusValues);

    bool ok = false;
    const uint32_t extendedFlags = _extendedFlagsEdit->text().toUInt(&ok, 16);
    if (ok) pro->commonItemData.flagsExt = extendedFlags;
}

bool ProCritterWidget::canHandle(const std::shared_ptr<Pro>& pro) const
{
    return pro && pro->type() == Pro::OBJECT_TYPE::CRITTER;
}

QString ProCritterWidget::getTabLabel() const
{
    return "Critter";
}

bool ProCritterWidget::hasValidExtendedFlags() const
{
    if (_extendedFlagsEdit == nullptr || !_extendedFlagsEdit->hasAcceptableInput()) return false;
    bool ok = false;
    (void)_extendedFlagsEdit->text().toUInt(&ok, 16);
    return ok;
}

void ProCritterWidget::updateAiPacketNameLabel()
{
    if (_aiPacketNameLabel == nullptr) return;
    const int packetNum = _aiPacketEdit->value();
    if (const AiPacket* packet = _aiTxt.byPacketNum(packetNum)) {
        _aiPacketNameLabel->setText(QString::fromStdString(packet->name));
    } else if (_aiTxt.size() == 0) {
        _aiPacketNameLabel->clear();
    } else {
        _aiPacketNameLabel->setText(QStringLiteral("(not in ai.txt)"));
    }
}

void ProCritterWidget::updateHeadFidLabel()
{
    if (!_headFidLabel) return;
    if (_headFid <= 0) {
        _headFidLabel->setText("No FRM");
        return;
    }

    std::string frmPath;
    try {
        frmPath = _resources.frmResolver().resolve(static_cast<unsigned int>(_headFid));
    } catch (const std::exception& exception) {
        spdlog::warn("ProCritterWidget: failed to resolve head FID {}: {}", _headFid, exception.what());
        frmPath.clear();
    }
    if (frmPath.empty()) {
        _headFidLabel->setText(QString("Invalid FID (%1)").arg(_headFid));
        return;
    }
    _headFidLabel->setText(QString::fromStdString(std::filesystem::path(frmPath).filename().string()));
}

uint32_t ProCritterWidget::currentCritterFlags() const
{
    uint32_t flags = _originalCritterFlags & ~CritterKnownFlags;
    if (_barterCheck->isChecked()) flags = Pro::setFlag(flags, Pro::CritterFlags::CRITTER_BARTER);
    if (_noStealCheck->isChecked()) flags = Pro::setFlag(flags, Pro::CritterFlags::CRITTER_NO_STEAL);
    if (_noDropCheck->isChecked()) flags = Pro::setFlag(flags, Pro::CritterFlags::CRITTER_NO_DROP);
    if (_noLimbsCheck->isChecked()) flags = Pro::setFlag(flags, Pro::CritterFlags::CRITTER_NO_LIMBS);
    if (_noAgeCheck->isChecked()) flags = Pro::setFlag(flags, Pro::CritterFlags::CRITTER_NO_AGE);
    if (_noHealCheck->isChecked()) flags = Pro::setFlag(flags, Pro::CritterFlags::CRITTER_NO_HEAL);
    if (_invulnerableCheck->isChecked()) flags = Pro::setFlag(flags, Pro::CritterFlags::CRITTER_INVULNERABLE);
    if (_noFlattenCheck->isChecked()) flags = Pro::setFlag(flags, Pro::CritterFlags::CRITTER_FLAT);
    if (_specialDeathCheck->isChecked()) flags = Pro::setFlag(flags, Pro::CritterFlags::CRITTER_SPECIAL_DEATH);
    if (_longLimbsCheck->isChecked()) flags = Pro::setFlag(flags, Pro::CritterFlags::CRITTER_LONG_LIMBS);
    if (_noKnockbackCheck->isChecked()) flags = Pro::setFlag(flags, Pro::CritterFlags::CRITTER_NO_KNOCKBACK);
    return flags;
}

} // namespace geck
