#include "NewFissionMapDialog.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <string>
#include <utility>
#include <vector>

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QRegularExpression>
#include <QRegularExpressionValidator>
#include <QSpinBox>
#include <QTabWidget>
#include <QVBoxLayout>

namespace geck {
namespace {

std::string upperAscii(std::string value)
{
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c) {
        return static_cast<char>(std::toupper(c));
    });
    return value;
}

std::string lowerAscii(std::string value)
{
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return value;
}

std::string uniqueName(std::string base, const std::vector<std::string>& used, std::size_t maxLength)
{
    if (base.empty()) {
        base = "newmap";
    }
    if (base.size() > maxLength) {
        base.resize(maxLength);
    }
    const auto exists = [&used](const std::string& candidate) {
        const std::string normalized = lowerAscii(candidate);
        return std::any_of(used.begin(), used.end(), [&normalized](const std::string& value) {
            return lowerAscii(value) == normalized;
        });
    };
    if (!exists(base)) {
        return base;
    }
    for (unsigned suffix = 2; suffix < 10000; ++suffix) {
        const std::string tail = std::to_string(suffix);
        std::string candidate = base.substr(0, maxLength - tail.size()) + tail;
        if (!exists(candidate)) {
            return candidate;
        }
    }
    return base.substr(0, maxLength - 1) + "2";
}

QLineEdit* makeNameEdit(const QString& value, int maxLength, const QString& pattern, QWidget* parent)
{
    auto* edit = new QLineEdit(value, parent);
    edit->setMaxLength(maxLength);
    edit->setValidator(new QRegularExpressionValidator(QRegularExpression(pattern), edit));
    return edit;
}

QSpinBox* makeSpinBox(int minimum, int maximum, int value, QWidget* parent)
{
    auto* spin = new QSpinBox(parent);
    spin->setRange(minimum, maximum);
    spin->setValue(value);
    return spin;
}

} // namespace

NewFissionMapDialog::NewFissionMapDialog(
    const project::ProjectDescriptor& descriptor,
    const project::FissionMapProject& existing,
    QWidget* parent)
    : QDialog(parent)
    , _descriptor(descriptor)
    , _existing(existing)
{
    setWindowTitle(tr("Create FISSION Project Map"));
    setModal(true);

    std::vector<std::string> usedMapNames;
    std::vector<std::string> usedLookups;
    usedMapNames.reserve(existing.maps.size());
    usedLookups.reserve(existing.maps.size());
    for (const auto& map : existing.maps) {
        usedMapNames.push_back(map.mapName);
        usedLookups.push_back(map.lookupName);
    }
    std::string mapBase = descriptor.internalName.substr(0, 8);
    mapBase.erase(std::remove_if(mapBase.begin(), mapBase.end(), [](unsigned char c) {
        return !((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')
            || (c >= '0' && c <= '9') || c == '_');
    }), mapBase.end());
    if (mapBase.empty()) {
        mapBase = "newmap";
    }
    const std::string mapName = uniqueName(lowerAscii(mapBase), usedMapNames, 8);
    const std::string lookupName = uniqueName(upperAscii(mapName), usedLookups, 39);
    const QString displayName = QString::fromStdString(descriptor.displayName);

    auto* layout = new QVBoxLayout(this);
    auto* tabs = new QTabWidget(this);

    auto* mapTab = new QWidget(tabs);
    auto* mapForm = new QFormLayout(mapTab);
    mapForm->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
    _mapNameEdit = makeNameEdit(QString::fromStdString(mapName), 8, QStringLiteral("[A-Za-z0-9_]{0,8}"), mapTab);
    _mapNameEdit->setObjectName(QStringLiteral("mapFileName"));
    mapForm->addRow(tr("Map filename (without extension):"), _mapNameEdit);
    _lookupNameEdit = makeNameEdit(QString::fromStdString(lookupName), 39,
        QStringLiteral("[A-Za-z0-9_]{0,39}"), mapTab);
    _lookupNameEdit->setObjectName(QStringLiteral("mapLookupName"));
    _lookupNameEdit->setToolTip(tr("This is the name FISSION uses in its map files and world-map links. It is separate from the .map filename."));
    mapForm->addRow(tr("Map name used by FISSION:"), _lookupNameEdit);
    _musicEdit = new QLineEdit(mapTab);
    _musicEdit->setObjectName(QStringLiteral("mapMusic"));
    mapForm->addRow(tr("Music (optional):"), _musicEdit);

    const std::array<QString, 3> defaultLabels{{
        displayName + tr(" - Surface"),
        displayName + tr(" - Elevation 2"),
        displayName + tr(" - Elevation 3"),
    }};
    const std::array<QString, 3> elevationLabels{{
        tr("Elevation 1 name:"), tr("Elevation 2 name:"), tr("Elevation 3 name:"),
    }};
    for (std::size_t index = 0; index < 3; ++index) {
        _elevationNameEdits[index] = new QLineEdit(defaultLabels[index], mapTab);
        _elevationNameEdits[index]->setObjectName(QStringLiteral("elevationName%1").arg(static_cast<int>(index + 1)));
        mapForm->addRow(elevationLabels[index], _elevationNameEdits[index]);
    }
    _savedCheck = new QCheckBox(tr("Save map state in-game"), mapTab);
    _savedCheck->setChecked(true);
    _automapCheck = new QCheckBox(tr("Show on automap"), mapTab);
    _automapCheck->setChecked(true);
    mapForm->addRow(QString(), _savedCheck);
    mapForm->addRow(QString(), _automapCheck);
    tabs->addTab(mapTab, tr("Map"));

    auto* worldTab = new QWidget(tabs);
    auto* worldLayout = new QVBoxLayout(worldTab);
    auto* worldForm = new QFormLayout();
    worldForm->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
    _areaModeCombo = new QComboBox(worldTab);
    _areaModeCombo->setObjectName(QStringLiteral("worldAreaMode"));
    _areaModeCombo->addItem(tr("Create a new world-map area"), 1);
    _areaModeCombo->addItem(tr("Do not add a world-map location"), 0);
    if (!existing.areas.empty()) {
        _areaModeCombo->addItem(tr("Add an entrance to an existing area"), 2);
    }
    worldForm->addRow(tr("World-map placement:"), _areaModeCombo);
    worldLayout->addLayout(worldForm);

    auto* newAreaGroup = new QGroupBox(tr("New world-map area"), worldTab);
    newAreaGroup->setObjectName(QStringLiteral("newAreaGroup"));
    auto* areaForm = new QFormLayout(newAreaGroup);
    std::vector<std::string> usedAreaNames;
    usedAreaNames.reserve(existing.areas.size());
    for (const auto& area : existing.areas) {
        usedAreaNames.push_back(area.name);
    }
    _areaNameEdit = makeNameEdit(QString::fromStdString(uniqueName(upperAscii(mapName), usedAreaNames, 39)),
        39, QStringLiteral("[A-Za-z0-9_]{0,39}"), newAreaGroup);
    _areaNameEdit->setObjectName(QStringLiteral("worldAreaName"));
    areaForm->addRow(tr("Internal area name:"), _areaNameEdit);
    _areaDisplayNameEdit = new QLineEdit(displayName, newAreaGroup);
    _areaDisplayNameEdit->setObjectName(QStringLiteral("worldAreaDisplayName"));
    areaForm->addRow(tr("World-map display name:"), _areaDisplayNameEdit);
    _worldXSpin = makeSpinBox(-32768, 32767, 400, newAreaGroup);
    _worldYSpin = makeSpinBox(-32768, 32767, 300, newAreaGroup);
    areaForm->addRow(tr("World-map X:"), _worldXSpin);
    areaForm->addRow(tr("World-map Y:"), _worldYSpin);
    _areaSizeCombo = new QComboBox(newAreaGroup);
    _areaSizeCombo->addItem(tr("Small"), static_cast<int>(project::FissionAreaSize::Small));
    _areaSizeCombo->addItem(tr("Medium"), static_cast<int>(project::FissionAreaSize::Medium));
    _areaSizeCombo->addItem(tr("Large"), static_cast<int>(project::FissionAreaSize::Large));
    _areaSizeCombo->setCurrentIndex(1);
    areaForm->addRow(tr("Area size:"), _areaSizeCombo);
    _startOnCheck = new QCheckBox(tr("Known at game start"), newAreaGroup);
    _lockedCheck = new QCheckBox(tr("Locked (cannot be discovered normally)"), newAreaGroup);
    areaForm->addRow(QString(), _startOnCheck);
    areaForm->addRow(QString(), _lockedCheck);
    worldLayout->addWidget(newAreaGroup);

    auto* existingAreaGroup = new QGroupBox(tr("Existing world-map area"), worldTab);
    existingAreaGroup->setObjectName(QStringLiteral("existingAreaGroup"));
    auto* existingForm = new QFormLayout(existingAreaGroup);
    _existingAreaCombo = new QComboBox(existingAreaGroup);
    _existingAreaCombo->setObjectName(QStringLiteral("existingWorldArea"));
    for (std::size_t index = 0; index < existing.areas.size(); ++index) {
        const auto& area = existing.areas[index];
        const QString label = QStringLiteral("%1 (%2)")
            .arg(QString::fromStdString(area.displayName), QString::fromStdString(area.name));
        _existingAreaCombo->addItem(label, static_cast<qulonglong>(index));
    }
    existingForm->addRow(tr("Area:"), _existingAreaCombo);
    worldLayout->addWidget(existingAreaGroup);

    auto* entranceGroup = new QGroupBox(tr("Map entrance"), worldTab);
    entranceGroup->setObjectName(QStringLiteral("mapEntranceGroup"));
    auto* entranceForm = new QFormLayout(entranceGroup);
    _entranceLabelEdit = new QLineEdit(displayName + tr(" - Main Entrance"), entranceGroup);
    _entranceLabelEdit->setObjectName(QStringLiteral("mapEntranceLabel"));
    entranceForm->addRow(tr("Entrance label:"), _entranceLabelEdit);
    _townXSpin = makeSpinBox(-32768, 32767, 100, entranceGroup);
    _townYSpin = makeSpinBox(-32768, 32767, 100, entranceGroup);
    entranceForm->addRow(tr("Town-map X:"), _townXSpin);
    entranceForm->addRow(tr("Town-map Y:"), _townYSpin);
    _entranceElevationCombo = new QComboBox(entranceGroup);
    _entranceElevationCombo->addItem(tr("Any elevation"), -1);
    _entranceElevationCombo->addItem(tr("Elevation 1"), 0);
    _entranceElevationCombo->addItem(tr("Elevation 2"), 1);
    _entranceElevationCombo->addItem(tr("Elevation 3"), 2);
    entranceForm->addRow(tr("Map elevation:"), _entranceElevationCombo);
    _entranceTileSpin = makeSpinBox(-1, 39999, -1, entranceGroup);
    entranceForm->addRow(tr("Map tile (-1 = unspecified):"), _entranceTileSpin);
    _entranceRotationCombo = new QComboBox(entranceGroup);
    for (const int rotation : { 0, 2, 4, 6 }) {
        _entranceRotationCombo->addItem(QString::number(rotation), rotation);
    }
    entranceForm->addRow(tr("Rotation:"), _entranceRotationCombo);
    worldLayout->addWidget(entranceGroup);
    worldLayout->addStretch(1);

    connect(_areaModeCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
        [this, newAreaGroup, existingAreaGroup, entranceGroup] {
            const int mode = _areaModeCombo->currentData().toInt();
            newAreaGroup->setVisible(mode == 1);
            existingAreaGroup->setVisible(mode == 2);
            entranceGroup->setVisible(mode != 0);
        });
    updateAreaControls();
    tabs->addTab(worldTab, tr("World Map"));

    layout->addWidget(new QLabel(
        tr("The map and its FISSION settings will be created inside this project. "
           "The base-game installation will not be modified."), this));
    layout->addWidget(tabs, 1);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Cancel, this);
    auto* createButton = buttons->addButton(tr("Create Map"), QDialogButtonBox::AcceptRole);
    createButton->setObjectName(QStringLiteral("createFissionMapButton"));
    createButton->setDefault(true);
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, this, &NewFissionMapDialog::acceptChanges);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    resize(640, 720);
}

std::optional<NewFissionMapRequest> NewFissionMapDialog::takeRequest()
{
    return std::move(_request);
}

void NewFissionMapDialog::updateAreaControls()
{
    const int mode = _areaModeCombo->currentData().toInt();
    for (QWidget* child : findChildren<QWidget*>()) {
        if (child->objectName() == QStringLiteral("newAreaGroup")) {
            child->setVisible(mode == 1);
        } else if (child->objectName() == QStringLiteral("existingAreaGroup")) {
            child->setVisible(mode == 2);
        } else if (child->objectName() == QStringLiteral("mapEntranceGroup")) {
            child->setVisible(mode != 0);
        }
    }
}

void NewFissionMapDialog::acceptChanges()
{
    NewFissionMapRequest request;
    request.map.lookupName = _lookupNameEdit->text().trimmed().toStdString();
    request.map.mapName = lowerAscii(_mapNameEdit->text().trimmed().toStdString());
    request.map.saved = _savedCheck->isChecked();
    request.map.automap = _automapCheck->isChecked();
    request.map.music = _musicEdit->text().trimmed().toStdString();
    for (std::size_t index = 0; index < request.map.elevationNames.size(); ++index) {
        request.map.elevationNames[index] = _elevationNameEdits[index]->text().trimmed().toStdString();
    }

    project::FissionMapProject candidate = _existing;
    candidate.maps.push_back(request.map);
    const int areaMode = _areaModeCombo->currentData().toInt();
    if (areaMode != 0) {
        project::FissionMapEntrance entrance;
        entrance.enabled = true;
        entrance.townX = _townXSpin->value();
        entrance.townY = _townYSpin->value();
        entrance.lookupName = request.map.lookupName;
        entrance.elevation = _entranceElevationCombo->currentData().toInt();
        entrance.tile = _entranceTileSpin->value();
        entrance.rotation = _entranceRotationCombo->currentData().toInt();
        entrance.label = _entranceLabelEdit->text().trimmed().toStdString();
        request.entrance = entrance;

        if (areaMode == 1) {
            project::FissionWorldmapArea area;
            area.name = _areaNameEdit->text().trimmed().toStdString();
            area.displayName = _areaDisplayNameEdit->text().trimmed().toStdString();
            area.worldX = _worldXSpin->value();
            area.worldY = _worldYSpin->value();
            area.startOn = _startOnCheck->isChecked();
            area.locked = _lockedCheck->isChecked();
            area.size = static_cast<project::FissionAreaSize>(_areaSizeCombo->currentData().toInt());
            area.entrances.push_back(entrance);
            request.newArea = std::move(area);
            candidate.areas.push_back(*request.newArea);
        } else {
            const qulonglong rawIndex = _existingAreaCombo->currentData().toULongLong();
            if (rawIndex >= candidate.areas.size()) {
                QMessageBox::warning(this, tr("Invalid World-map Area"), tr("Select an existing world-map area."));
                return;
            }
            request.existingAreaIndex = static_cast<std::size_t>(rawIndex);
            candidate.areas[static_cast<std::size_t>(rawIndex)].entrances.push_back(entrance);
        }
    }

    const auto issues = project::validateFissionMapProject(_descriptor, candidate);
    if (!issues.empty()) {
        QMessageBox::warning(this, tr("Invalid FISSION Map"),
            QString::fromStdString(issues.front().field + ": " + issues.front().message));
        return;
    }

    _request = std::move(request);
    accept();
}

} // namespace geck
