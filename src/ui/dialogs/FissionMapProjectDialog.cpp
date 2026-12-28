#include "FissionMapProjectDialog.h"

#include <algorithm>
#include <cctype>
#include <string>
#include <system_error>
#include <utility>

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSpinBox>
#include <QStringList>
#include <QSignalBlocker>
#include <QSplitter>
#include <QStackedWidget>
#include <QVBoxLayout>
#include <QTreeWidget>
#include <QTreeWidgetItem>
#include <QVariant>

#include "project/FissionMapProject.h"

namespace geck {
namespace {

constexpr int kKindRole = Qt::UserRole + 1;
constexpr int kPrimaryIndexRole = Qt::UserRole + 2;
constexpr int kSecondaryIndexRole = Qt::UserRole + 3;
constexpr int kMapNameRole = Qt::UserRole + 4;

QString fromUtf8(const std::string& value)
{
    return QString::fromUtf8(value.data(), static_cast<qsizetype>(value.size()));
}

QSpinBox* makeSpinBox(int minimum, int maximum, QWidget* parent)
{
    auto* spin = new QSpinBox(parent);
    spin->setRange(minimum, maximum);
    return spin;
}

bool sameLookupName(const std::string& left, const std::string& right)
{
    if (left.size() != right.size()) {
        return false;
    }
    return std::equal(left.begin(), left.end(), right.begin(), [](unsigned char a, unsigned char b) {
        return std::tolower(a) == std::tolower(b);
    });
}

bool validFissionMapName(const std::string& value)
{
    if (value.empty() || value.size() > 8) {
        return false;
    }
    return std::all_of(value.begin(), value.end(), [](unsigned char c) {
        return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')
            || (c >= '0' && c <= '9') || c == '_';
    });
}

std::string upperAscii(std::string value)
{
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c) {
        return c >= 'a' && c <= 'z' ? static_cast<char>(c - ('a' - 'A')) : static_cast<char>(c);
    });
    return value;
}

bool isWithin(const std::filesystem::path& root, const std::filesystem::path& path)
{
    const auto relative = path.lexically_relative(root);
    if (relative.empty() || relative.is_absolute()) {
        return false;
    }
    for (const auto& part : relative) {
        if (part == "..") {
            return false;
        }
    }
    return true;
}

QString mapDisplayText(const project::FissionMapDefinition& map)
{
    return QStringLiteral("%1  (%2.map)").arg(fromUtf8(map.lookupName), fromUtf8(map.mapName));
}

} // namespace

FissionMapProjectDialog::FissionMapProjectDialog(
    const project::ProjectDescriptor& descriptor,
    const project::FissionMapProject& mapProject,
    const std::filesystem::path& workspaceRoot,
    QWidget* parent)
    : QDialog(parent)
    , _descriptor(descriptor)
    , _workingCopy(mapProject)
    , _workspaceRoot(workspaceRoot)
{
    setWindowTitle(tr("Project Maps and World Map"));
    setModal(true);

    auto* rootLayout = new QVBoxLayout(this);
    auto* splitter = new QSplitter(Qt::Horizontal, this);

    auto* leftPanel = new QWidget(splitter);
    auto* leftLayout = new QVBoxLayout(leftPanel);
    leftLayout->setContentsMargins(0, 0, 0, 0);
    auto* treeTitle = new QLabel(tr("Maps and World Map"), leftPanel);
    treeTitle->setStyleSheet(QStringLiteral("font-weight: 600;"));
    leftLayout->addWidget(treeTitle);

    _tree = new QTreeWidget(leftPanel);
    _tree->setObjectName(QStringLiteral("fissionMapProjectTree"));
    _tree->setHeaderHidden(true);
    _tree->setMinimumWidth(270);
    leftLayout->addWidget(_tree, 1);

    _addAreaButton = new QPushButton(tr("Add World Map Area"), leftPanel);
    _addAreaButton->setObjectName(QStringLiteral("addFissionWorldmapAreaButton"));
    leftLayout->addWidget(_addAreaButton);

    auto* entranceButtons = new QHBoxLayout();
    _addEntranceButton = new QPushButton(tr("Add Entrance"), leftPanel);
    _addEntranceButton->setObjectName(QStringLiteral("addFissionEntranceButton"));
    _removeEntranceButton = new QPushButton(tr("Remove Entrance"), leftPanel);
    _removeEntranceButton->setObjectName(QStringLiteral("removeFissionEntranceButton"));
    entranceButtons->addWidget(_addEntranceButton);
    entranceButtons->addWidget(_removeEntranceButton);
    leftLayout->addLayout(entranceButtons);

    _pages = new QStackedWidget(splitter);
    _pages->setObjectName(QStringLiteral("fissionMapProjectPages"));

    auto* overviewPage = new QWidget(_pages);
    auto* overviewLayout = new QVBoxLayout(overviewPage);
    _overviewLabel = new QLabel(overviewPage);
    _overviewLabel->setObjectName(QStringLiteral("fissionMapProjectOverview"));
    _overviewLabel->setWordWrap(true);
    _overviewLabel->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    overviewLayout->addWidget(_overviewLabel);
    overviewLayout->addStretch(1);
    _pages->addWidget(overviewPage);

    auto* mapPage = new QWidget(_pages);
    auto* mapLayout = new QVBoxLayout(mapPage);
    auto* mapForm = new QFormLayout();
    mapForm->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
    _mapLookupNameEdit = new QLineEdit(mapPage);
    _mapLookupNameEdit->setObjectName(QStringLiteral("editFissionMapLookupName"));
    mapForm->addRow(tr("Map name used by FISSION:"), _mapLookupNameEdit);
    _mapFileNameEdit = new QLineEdit(mapPage);
    _mapFileNameEdit->setObjectName(QStringLiteral("fissionMapFileName"));
    _mapFileNameEdit->setReadOnly(true);
    _mapFileNameEdit->setToolTip(tr("The map filename is fixed after creation so the file and its FISSION settings stay together."));
    mapForm->addRow(tr("Map file (fixed):"), _mapFileNameEdit);
    _mapSavedCheck = new QCheckBox(tr("Save map state in-game"), mapPage);
    _mapSavedCheck->setObjectName(QStringLiteral("editFissionMapSaved"));
    mapForm->addRow(QString(), _mapSavedCheck);
    _mapAutomapCheck = new QCheckBox(tr("Show on automap"), mapPage);
    _mapAutomapCheck->setObjectName(QStringLiteral("editFissionMapAutomap"));
    mapForm->addRow(QString(), _mapAutomapCheck);
    _mapMusicEdit = new QLineEdit(mapPage);
    _mapMusicEdit->setObjectName(QStringLiteral("editFissionMapMusic"));
    mapForm->addRow(tr("Music name:"), _mapMusicEdit);
    for (std::size_t index = 0; index < 3; ++index) {
        _mapElevationNameEdits[index] = new QLineEdit(mapPage);
        _mapElevationNameEdits[index]->setObjectName(QStringLiteral("editFissionMapElevation%1").arg(static_cast<qulonglong>(index)));
        mapForm->addRow(tr("Elevation %1 label:").arg(static_cast<qulonglong>(index + 1)), _mapElevationNameEdits[index]);
    }
    auto* mapNote = new QLabel(
        tr("The map filename is kept fixed. Renaming a map requires moving the MAPS file and updating its header and every FISSION file that refers to it."),
        mapPage);
    mapNote->setWordWrap(true);
    mapLayout->addLayout(mapForm);
    mapLayout->addWidget(mapNote);
    mapLayout->addStretch(1);
    _pages->addWidget(mapPage);

    auto* areaPage = new QWidget(_pages);
    auto* areaLayout = new QVBoxLayout(areaPage);
    auto* areaForm = new QFormLayout();
    areaForm->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
    _areaNameEdit = new QLineEdit(areaPage);
    _areaNameEdit->setObjectName(QStringLiteral("editFissionAreaName"));
    areaForm->addRow(tr("Internal area name:"), _areaNameEdit);
    _areaDisplayNameEdit = new QLineEdit(areaPage);
    _areaDisplayNameEdit->setObjectName(QStringLiteral("editFissionAreaDisplayName"));
    areaForm->addRow(tr("World-map display name:"), _areaDisplayNameEdit);
    _areaWorldXSpin = makeSpinBox(-32768, 32767, areaPage);
    _areaWorldXSpin->setObjectName(QStringLiteral("editFissionAreaWorldX"));
    areaForm->addRow(tr("World-map X:"), _areaWorldXSpin);
    _areaWorldYSpin = makeSpinBox(-32768, 32767, areaPage);
    _areaWorldYSpin->setObjectName(QStringLiteral("editFissionAreaWorldY"));
    areaForm->addRow(tr("World-map Y:"), _areaWorldYSpin);
    _areaSizeCombo = new QComboBox(areaPage);
    _areaSizeCombo->setObjectName(QStringLiteral("editFissionAreaSize"));
    _areaSizeCombo->addItem(tr("Small"), static_cast<int>(project::FissionAreaSize::Small));
    _areaSizeCombo->addItem(tr("Medium"), static_cast<int>(project::FissionAreaSize::Medium));
    _areaSizeCombo->addItem(tr("Large"), static_cast<int>(project::FissionAreaSize::Large));
    areaForm->addRow(tr("Area size:"), _areaSizeCombo);
    _areaStartOnCheck = new QCheckBox(tr("Known at game start"), areaPage);
    _areaStartOnCheck->setObjectName(QStringLiteral("editFissionAreaStartOn"));
    areaForm->addRow(QString(), _areaStartOnCheck);
    _areaLockedCheck = new QCheckBox(tr("Locked (cannot be discovered normally)"), areaPage);
    _areaLockedCheck->setObjectName(QStringLiteral("editFissionAreaLocked"));
    areaForm->addRow(QString(), _areaLockedCheck);
    _areaTownMapArtIndexLabel = new QLabel(areaPage);
    _areaTownMapArtIndexLabel->setObjectName(QStringLiteral("fissionAreaTownMapArtIndex"));
    areaForm->addRow(tr("Town-map art index:"), _areaTownMapArtIndexLabel);
    _areaTownMapLabelArtIndexLabel = new QLabel(areaPage);
    _areaTownMapLabelArtIndexLabel->setObjectName(QStringLiteral("fissionAreaTownMapLabelArtIndex"));
    areaForm->addRow(tr("Town-map label art index:"), _areaTownMapLabelArtIndexLabel);
    areaLayout->addLayout(areaForm);
    areaLayout->addWidget(new QLabel(
        tr("Entrances for this area are listed under it in the left-hand tree. Select an entrance to edit its map link and town-map position."),
        areaPage));
    areaLayout->addStretch(1);
    _pages->addWidget(areaPage);

    auto* entrancePage = new QWidget(_pages);
    auto* entranceLayout = new QVBoxLayout(entrancePage);
    auto* entranceForm = new QFormLayout();
    entranceForm->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
    _entranceMapCombo = new QComboBox(entrancePage);
    _entranceMapCombo->setObjectName(QStringLiteral("editFissionEntranceMap"));
    entranceForm->addRow(tr("Linked project map:"), _entranceMapCombo);
    _entranceEnabledCheck = new QCheckBox(tr("Entrance is enabled"), entrancePage);
    _entranceEnabledCheck->setObjectName(QStringLiteral("editFissionEntranceEnabled"));
    entranceForm->addRow(QString(), _entranceEnabledCheck);
    _entranceLabelEdit = new QLineEdit(entrancePage);
    _entranceLabelEdit->setObjectName(QStringLiteral("editFissionEntranceLabel"));
    entranceForm->addRow(tr("World-map label:"), _entranceLabelEdit);
    _entranceTownXSpin = makeSpinBox(-32768, 32767, entrancePage);
    _entranceTownXSpin->setObjectName(QStringLiteral("editFissionEntranceTownX"));
    entranceForm->addRow(tr("Town-map X:"), _entranceTownXSpin);
    _entranceTownYSpin = makeSpinBox(-32768, 32767, entrancePage);
    _entranceTownYSpin->setObjectName(QStringLiteral("editFissionEntranceTownY"));
    entranceForm->addRow(tr("Town-map Y:"), _entranceTownYSpin);
    _entranceElevationCombo = new QComboBox(entrancePage);
    _entranceElevationCombo->setObjectName(QStringLiteral("editFissionEntranceElevation"));
    _entranceElevationCombo->addItem(tr("Any elevation"), -1);
    _entranceElevationCombo->addItem(tr("Elevation 1"), 0);
    _entranceElevationCombo->addItem(tr("Elevation 2"), 1);
    _entranceElevationCombo->addItem(tr("Elevation 3"), 2);
    entranceForm->addRow(tr("Map elevation:"), _entranceElevationCombo);
    _entranceTileSpin = makeSpinBox(-1, 39999, entrancePage);
    _entranceTileSpin->setObjectName(QStringLiteral("editFissionEntranceTile"));
    entranceForm->addRow(tr("Map tile (-1 = unspecified):"), _entranceTileSpin);
    _entranceRotationCombo = new QComboBox(entrancePage);
    _entranceRotationCombo->setObjectName(QStringLiteral("editFissionEntranceRotation"));
    for (const int rotation : { 0, 2, 4, 6 }) {
        _entranceRotationCombo->addItem(QString::number(rotation), rotation);
    }
    entranceForm->addRow(tr("Rotation:"), _entranceRotationCombo);
    entranceLayout->addLayout(entranceForm);
    entranceLayout->addStretch(1);
    _pages->addWidget(entrancePage);

    auto* availableMapPage = new QWidget(_pages);
    auto* availableMapLayout = new QVBoxLayout(availableMapPage);
    _availableMapNameLabel = new QLabel(availableMapPage);
    _availableMapNameLabel->setObjectName(QStringLiteral("availableProjectMapName"));
    _availableMapNameLabel->setStyleSheet(QStringLiteral("font-weight: 600;"));
    availableMapLayout->addWidget(_availableMapNameLabel);
    _availableMapInfoLabel = new QLabel(availableMapPage);
    _availableMapInfoLabel->setObjectName(QStringLiteral("availableProjectMapInfo"));
    _availableMapInfoLabel->setWordWrap(true);
    availableMapLayout->addWidget(_availableMapInfoLabel);
    _useMapButton = new QPushButton(tr("Use This Map"), availableMapPage);
    _useMapButton->setObjectName(QStringLiteral("useExistingFissionMapButton"));
    availableMapLayout->addWidget(_useMapButton);
    availableMapLayout->addStretch(1);
    _pages->addWidget(availableMapPage);

    splitter->addWidget(leftPanel);
    splitter->addWidget(_pages);
    splitter->setStretchFactor(0, 1);
    splitter->setStretchFactor(1, 2);
    rootLayout->addWidget(splitter, 1);

    auto* note = new QLabel(
        tr("Changes are kept in this dialog until Save is pressed. MUCK updates the FISSION map, world-map and message files together; the project MAPS files are not moved or modified."),
        this);
    note->setWordWrap(true);
    rootLayout->addWidget(note);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Cancel, this);
    auto* saveButton = buttons->addButton(tr("Save Changes"), QDialogButtonBox::AcceptRole);
    saveButton->setObjectName(QStringLiteral("saveFissionMapProjectButton"));
    saveButton->setDefault(true);
    rootLayout->addWidget(buttons);

    connect(_tree, &QTreeWidget::currentItemChanged, this,
        &FissionMapProjectDialog::handleCurrentItemChanged);
    connect(_useMapButton, &QPushButton::clicked, this,
        &FissionMapProjectDialog::useSelectedMap);
    connect(_addAreaButton, &QPushButton::clicked, this, &FissionMapProjectDialog::addArea);
    connect(_addEntranceButton, &QPushButton::clicked, this, &FissionMapProjectDialog::addEntrance);
    connect(_removeEntranceButton, &QPushButton::clicked, this, &FissionMapProjectDialog::removeEntrance);
    connect(buttons, &QDialogButtonBox::accepted, this, &FissionMapProjectDialog::acceptChanges);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    refreshAvailableMaps();
    populateTree();
    resize(960, 680);
}

std::optional<project::FissionMapProject> FissionMapProjectDialog::takeUpdatedProject()
{
    return std::move(_updatedProject);
}

void FissionMapProjectDialog::populateTree(ItemKind selectKind, int primaryIndex, int secondaryIndex)
{
    const QSignalBlocker blocker(_tree);
    _tree->clear();
    auto* mapsRoot = new QTreeWidgetItem(_tree, { tr("Maps") });
    mapsRoot->setData(0, kKindRole, static_cast<int>(ItemKind::Overview));
    mapsRoot->setExpanded(true);
    auto* usedMapsRoot = new QTreeWidgetItem(mapsRoot, {
        tr("Used by this mod (%1)").arg(static_cast<qulonglong>(_workingCopy.maps.size()))
    });
    usedMapsRoot->setData(0, kKindRole, static_cast<int>(ItemKind::Overview));
    usedMapsRoot->setExpanded(true);
    auto* availableMapsRoot = new QTreeWidgetItem(mapsRoot, {
        tr("Other map files in MAPS (%1)").arg(static_cast<qulonglong>(_availableMapNames.size()))
    });
    availableMapsRoot->setData(0, kKindRole, static_cast<int>(ItemKind::Overview));
    availableMapsRoot->setExpanded(true);
    for (std::size_t index = 0; index < _workingCopy.maps.size(); ++index) {
        const auto& map = _workingCopy.maps[index];
        QStringList areas;
        for (const auto& area : _workingCopy.areas) {
            const bool linked = std::any_of(area.entrances.begin(), area.entrances.end(), [&map](const auto& entrance) {
                return sameLookupName(entrance.lookupName, map.lookupName);
            });
            if (linked) {
                areas.push_back(fromUtf8(area.displayName));
            }
        }
        const QString status = areas.isEmpty()
            ? tr("Not placed on the world map")
            : tr("World-map area: %1").arg(areas.join(QStringLiteral(", ")));
        auto* item = new QTreeWidgetItem(usedMapsRoot, { mapDisplayText(map) + QStringLiteral("  -  ") + status });
        item->setData(0, kKindRole, static_cast<int>(ItemKind::Map));
        item->setData(0, kPrimaryIndexRole, static_cast<int>(index));
        item->setToolTip(0, tr("Project map: MAPS/%1.map\n%2")
            .arg(fromUtf8(map.mapName), status));
        if (selectKind == ItemKind::Map && primaryIndex == static_cast<int>(index)) {
            _tree->setCurrentItem(item);
        }
    }

    for (const std::string& mapName : _availableMapNames) {
        auto* item = new QTreeWidgetItem(availableMapsRoot, { fromUtf8(mapName) + QStringLiteral(".map  -  Not yet used by this mod") });
        item->setData(0, kKindRole, static_cast<int>(ItemKind::AvailableMap));
        item->setData(0, kMapNameRole, fromUtf8(mapName));
        item->setToolTip(0, tr("This file is already in the project's MAPS folder. Select it to use it in this mod."));
    }

    auto* areasRoot = new QTreeWidgetItem(_tree, { tr("World Map Areas (%1)").arg(static_cast<qulonglong>(_workingCopy.areas.size())) });
    areasRoot->setData(0, kKindRole, static_cast<int>(ItemKind::Overview));
    areasRoot->setExpanded(true);
    for (std::size_t areaIndex = 0; areaIndex < _workingCopy.areas.size(); ++areaIndex) {
        const auto& area = _workingCopy.areas[areaIndex];
        auto* areaItem = new QTreeWidgetItem(areasRoot, {
            QStringLiteral("%1 (%2)").arg(fromUtf8(area.displayName), fromUtf8(area.name))
        });
        areaItem->setData(0, kKindRole, static_cast<int>(ItemKind::Area));
        areaItem->setData(0, kPrimaryIndexRole, static_cast<int>(areaIndex));
        if (selectKind == ItemKind::Area && primaryIndex == static_cast<int>(areaIndex)) {
            _tree->setCurrentItem(areaItem);
        }
        for (std::size_t entranceIndex = 0; entranceIndex < area.entrances.size(); ++entranceIndex) {
            const auto& entrance = area.entrances[entranceIndex];
            QString linkedMap = fromUtf8(entrance.lookupName);
            const auto mapIt = std::find_if(_workingCopy.maps.begin(), _workingCopy.maps.end(), [&entrance](const auto& map) {
                return sameLookupName(map.lookupName, entrance.lookupName);
            });
            if (mapIt != _workingCopy.maps.end()) {
                linkedMap = mapDisplayText(*mapIt);
            } else {
                linkedMap += tr(" (missing map)");
            }
            auto* entranceItem = new QTreeWidgetItem(areaItem, {
                tr("%1  ->  %2").arg(fromUtf8(entrance.label), linkedMap)
            });
            entranceItem->setData(0, kKindRole, static_cast<int>(ItemKind::Entrance));
            entranceItem->setData(0, kPrimaryIndexRole, static_cast<int>(areaIndex));
            entranceItem->setData(0, kSecondaryIndexRole, static_cast<int>(entranceIndex));
            if (selectKind == ItemKind::Entrance
                && primaryIndex == static_cast<int>(areaIndex)
                && secondaryIndex == static_cast<int>(entranceIndex)) {
                _tree->setCurrentItem(entranceItem);
            }
        }
    }

    if (_tree->currentItem() == nullptr) {
        if (_workingCopy.maps.empty() && !_workingCopy.areas.empty()) {
            _tree->setCurrentItem(areasRoot->child(0));
        } else if (usedMapsRoot->childCount() > 0) {
            _tree->setCurrentItem(usedMapsRoot->child(0));
        } else if (availableMapsRoot->childCount() > 0) {
            _tree->setCurrentItem(availableMapsRoot->child(0));
        } else {
            _tree->setCurrentItem(mapsRoot);
        }
    }
    showCurrentItem(_tree->currentItem());
}

void FissionMapProjectDialog::handleCurrentItemChanged(QTreeWidgetItem* current, QTreeWidgetItem* previous)
{
    Q_UNUSED(previous);
    commitCurrentPage();
    showCurrentItem(current);
}

void FissionMapProjectDialog::showCurrentItem(QTreeWidgetItem* item)
{
    _currentKind = ItemKind::Overview;
    _currentIndex = -1;
    _currentSubIndex = -1;
    if (item != nullptr) {
        const int rawKind = item->data(0, kKindRole).toInt();
        if (rawKind >= static_cast<int>(ItemKind::Map) && rawKind <= static_cast<int>(ItemKind::AvailableMap)) {
            _currentKind = static_cast<ItemKind>(rawKind);
            _currentIndex = item->data(0, kPrimaryIndexRole).toInt();
            _currentSubIndex = item->data(0, kSecondaryIndexRole).toInt();
        }
    }

    if (_currentKind == ItemKind::Map && _currentIndex >= 0
        && static_cast<std::size_t>(_currentIndex) < _workingCopy.maps.size()) {
        const auto& map = _workingCopy.maps[static_cast<std::size_t>(_currentIndex)];
        _mapLookupNameEdit->setText(fromUtf8(map.lookupName));
        _mapFileNameEdit->setText(fromUtf8(map.mapName) + QStringLiteral(".map"));
        _mapSavedCheck->setChecked(map.saved);
        _mapAutomapCheck->setChecked(map.automap);
        _mapMusicEdit->setText(fromUtf8(map.music));
        for (std::size_t index = 0; index < 3; ++index) {
            _mapElevationNameEdits[index]->setText(fromUtf8(map.elevationNames[index]));
        }
        _pages->setCurrentIndex(1);
    } else if (_currentKind == ItemKind::Area && _currentIndex >= 0
        && static_cast<std::size_t>(_currentIndex) < _workingCopy.areas.size()) {
        const auto& area = _workingCopy.areas[static_cast<std::size_t>(_currentIndex)];
        _areaNameEdit->setText(fromUtf8(area.name));
        _areaDisplayNameEdit->setText(fromUtf8(area.displayName));
        _areaWorldXSpin->setValue(area.worldX);
        _areaWorldYSpin->setValue(area.worldY);
        _areaSizeCombo->setCurrentIndex(_areaSizeCombo->findData(static_cast<int>(area.size)));
        _areaStartOnCheck->setChecked(area.startOn);
        _areaLockedCheck->setChecked(area.locked);
        _areaTownMapArtIndexLabel->setText(area.townMapArtIndex
            ? QString::number(*area.townMapArtIndex) : tr("Not assigned"));
        _areaTownMapLabelArtIndexLabel->setText(area.townMapLabelArtIndex
            ? QString::number(*area.townMapLabelArtIndex) : tr("Not assigned"));
        _pages->setCurrentIndex(2);
    } else if (_currentKind == ItemKind::Entrance && _currentIndex >= 0 && _currentSubIndex >= 0
        && static_cast<std::size_t>(_currentIndex) < _workingCopy.areas.size()
        && static_cast<std::size_t>(_currentSubIndex) < _workingCopy.areas[static_cast<std::size_t>(_currentIndex)].entrances.size()) {
        const auto& area = _workingCopy.areas[static_cast<std::size_t>(_currentIndex)];
        const auto& entrance = area.entrances[static_cast<std::size_t>(_currentSubIndex)];
        _entranceMapCombo->clear();
        int linkedMapIndex = -1;
        for (const auto& map : _workingCopy.maps) {
            _entranceMapCombo->addItem(mapDisplayText(map), fromUtf8(map.lookupName));
            if (sameLookupName(map.lookupName, entrance.lookupName)) {
                linkedMapIndex = _entranceMapCombo->count() - 1;
            }
        }
        if (linkedMapIndex < 0) {
            _entranceMapCombo->insertItem(0, tr("%1 (missing map)").arg(fromUtf8(entrance.lookupName)), fromUtf8(entrance.lookupName));
            linkedMapIndex = 0;
        }
        _entranceMapCombo->setCurrentIndex(linkedMapIndex);
        _entranceEnabledCheck->setChecked(entrance.enabled);
        _entranceLabelEdit->setText(fromUtf8(entrance.label));
        _entranceTownXSpin->setValue(entrance.townX);
        _entranceTownYSpin->setValue(entrance.townY);
        _entranceElevationCombo->setCurrentIndex(_entranceElevationCombo->findData(entrance.elevation));
        _entranceTileSpin->setValue(entrance.tile);
        _entranceRotationCombo->setCurrentIndex(_entranceRotationCombo->findData(entrance.rotation));
        _pages->setCurrentIndex(3);
    } else if (_currentKind == ItemKind::AvailableMap && item != nullptr) {
        const QString mapName = item->data(0, kMapNameRole).toString();
        _availableMapNameLabel->setText(mapName + QStringLiteral(".map"));
        _availableMapInfoLabel->setText(tr(
            "This map file is already in your project's MAPS folder, but it is not yet set up for this mod. "
            "Choose Use This Map to add its FISSION settings. The existing .map file will not be copied, moved or changed."));
        _pages->setCurrentIndex(4);
    } else {
        _overviewLabel->setText(tr(
            "Maps under 'Used by this mod' are already set up and can be edited.\n\n"
            "If you have another .map file in the project's MAPS folder, select it under 'Other map files in MAPS' and choose Use This Map.\n\n"
            "Select a world-map area to edit its name, position, size and discovery settings. Expand an area to edit its entrances."));
        _pages->setCurrentIndex(0);
    }
    updateEntranceButtons();
}

void FissionMapProjectDialog::commitCurrentPage()
{
    if (_currentKind == ItemKind::Map && _currentIndex >= 0
        && static_cast<std::size_t>(_currentIndex) < _workingCopy.maps.size()) {
        auto& map = _workingCopy.maps[static_cast<std::size_t>(_currentIndex)];
        const std::string previousLookup = map.lookupName;
        map.lookupName = _mapLookupNameEdit->text().trimmed().toStdString();
        map.saved = _mapSavedCheck->isChecked();
        map.automap = _mapAutomapCheck->isChecked();
        map.music = _mapMusicEdit->text().trimmed().toStdString();
        for (std::size_t index = 0; index < 3; ++index) {
            map.elevationNames[index] = _mapElevationNameEdits[index]->text().trimmed().toStdString();
        }
        if (previousLookup != map.lookupName) {
            for (auto& area : _workingCopy.areas) {
                for (auto& entrance : area.entrances) {
                    if (sameLookupName(entrance.lookupName, previousLookup)) {
                        entrance.lookupName = map.lookupName;
                    }
                }
            }
        }
    } else if (_currentKind == ItemKind::Area && _currentIndex >= 0
        && static_cast<std::size_t>(_currentIndex) < _workingCopy.areas.size()) {
        auto& area = _workingCopy.areas[static_cast<std::size_t>(_currentIndex)];
        area.name = _areaNameEdit->text().trimmed().toStdString();
        area.displayName = _areaDisplayNameEdit->text().trimmed().toStdString();
        area.worldX = _areaWorldXSpin->value();
        area.worldY = _areaWorldYSpin->value();
        area.size = static_cast<project::FissionAreaSize>(_areaSizeCombo->currentData().toInt());
        area.startOn = _areaStartOnCheck->isChecked();
        area.locked = _areaLockedCheck->isChecked();
    } else if (_currentKind == ItemKind::Entrance && _currentIndex >= 0 && _currentSubIndex >= 0
        && static_cast<std::size_t>(_currentIndex) < _workingCopy.areas.size()
        && static_cast<std::size_t>(_currentSubIndex) < _workingCopy.areas[static_cast<std::size_t>(_currentIndex)].entrances.size()) {
        auto& entrance = _workingCopy.areas[static_cast<std::size_t>(_currentIndex)].entrances[static_cast<std::size_t>(_currentSubIndex)];
        entrance.lookupName = _entranceMapCombo->currentData().toString().toStdString();
        entrance.enabled = _entranceEnabledCheck->isChecked();
        entrance.label = _entranceLabelEdit->text().trimmed().toStdString();
        entrance.townX = _entranceTownXSpin->value();
        entrance.townY = _entranceTownYSpin->value();
        entrance.elevation = _entranceElevationCombo->currentData().toInt();
        entrance.tile = _entranceTileSpin->value();
        entrance.rotation = _entranceRotationCombo->currentData().toInt();
    }
}

void FissionMapProjectDialog::refreshAvailableMaps()
{
    _availableMapNames.clear();

    std::error_code ec;
    const std::filesystem::path canonicalRoot = std::filesystem::canonical(_workspaceRoot, ec);
    if (ec) {
        return;
    }

    const std::filesystem::path mapsDirectory = _workspaceRoot / "MAPS";
    std::filesystem::directory_iterator iterator(mapsDirectory, ec);
    const std::filesystem::directory_iterator end;
    while (!ec && iterator != end) {
        const auto& path = iterator->path();
        std::error_code entryError;
        if (iterator->is_regular_file(entryError) && !entryError
            && path.extension() == ".map") {
            const std::string mapName = path.stem().string();
            if (validFissionMapName(mapName)
                && path.filename().string() == mapName + ".map") {
                const bool alreadyUsed = std::any_of(
                    _workingCopy.maps.begin(), _workingCopy.maps.end(), [&mapName](const auto& map) {
                        return sameLookupName(map.mapName, mapName);
                    });
                const std::filesystem::path canonicalFile = std::filesystem::canonical(path, entryError);
                if (!alreadyUsed && !entryError && isWithin(canonicalRoot, canonicalFile)) {
                    _availableMapNames.push_back(mapName);
                }
            }
        }
        iterator.increment(ec);
    }

    std::sort(_availableMapNames.begin(), _availableMapNames.end());
}

void FissionMapProjectDialog::useSelectedMap()
{
    commitCurrentPage();
    QTreeWidgetItem* item = _tree->currentItem();
    if (item == nullptr || static_cast<ItemKind>(item->data(0, kKindRole).toInt()) != ItemKind::AvailableMap) {
        return;
    }
    const std::string mapName = item->data(0, kMapNameRole).toString().toStdString();
    if (mapName.empty() || _workingCopy.maps.size() >= 500) {
        return;
    }

    std::error_code ec;
    const std::filesystem::path mapPath = _workspaceRoot / "MAPS" / (mapName + ".map");
    if (!std::filesystem::is_regular_file(mapPath, ec) || ec) {
        QMessageBox::warning(this, tr("Map No Longer Available"),
            tr("The selected map file could not be found in the project's MAPS folder. Refresh the project and try again."));
        refreshAvailableMaps();
        populateTree();
        return;
    }
    const std::filesystem::path canonicalRoot = std::filesystem::canonical(_workspaceRoot, ec);
    if (ec) {
        QMessageBox::warning(this, tr("Invalid Project Folder"), tr("The project folder could not be resolved."));
        return;
    }
    const std::filesystem::path canonicalMap = std::filesystem::canonical(mapPath, ec);
    if (ec || !isWithin(canonicalRoot, canonicalMap)) {
        QMessageBox::warning(this, tr("Map Outside Project"),
            tr("The selected map does not resolve to a file owned by this project."));
        refreshAvailableMaps();
        populateTree();
        return;
    }

    project::FissionMapDefinition map;
    map.mapName = mapName;
    map.lookupName = upperAscii(mapName);
    const std::string baseLookup = map.lookupName;
    unsigned suffix = 2;
    while (std::any_of(_workingCopy.maps.begin(), _workingCopy.maps.end(), [&map](const auto& existing) {
        return sameLookupName(existing.lookupName, map.lookupName);
    })) {
        const std::string suffixText = "_" + std::to_string(suffix++);
        map.lookupName = baseLookup.substr(0, 39 - suffixText.size()) + suffixText;
    }
    map.elevationNames = {
        mapName + " - Surface",
        mapName + " - Elevation 2",
        mapName + " - Elevation 3",
    };

    _workingCopy.maps.push_back(std::move(map));
    const int mapIndex = static_cast<int>(_workingCopy.maps.size() - 1);
    refreshAvailableMaps();
    populateTree(ItemKind::Map, mapIndex);
}

void FissionMapProjectDialog::updateEntranceButtons()
{
    _useMapButton->setEnabled(_currentKind == ItemKind::AvailableMap && _workingCopy.maps.size() < 500);
    _addAreaButton->setEnabled(!_workingCopy.maps.empty() && _workingCopy.areas.size() < 1000);
    const bool areaSelected = _currentKind == ItemKind::Area
        || _currentKind == ItemKind::Entrance;
    _addEntranceButton->setEnabled(areaSelected && !_workingCopy.maps.empty()
        && _currentIndex >= 0 && static_cast<std::size_t>(_currentIndex) < _workingCopy.areas.size()
        && _workingCopy.areas[static_cast<std::size_t>(_currentIndex)].entrances.size() < 10);
    const bool entranceSelected = _currentKind == ItemKind::Entrance
        && _currentIndex >= 0 && _currentSubIndex >= 0
        && static_cast<std::size_t>(_currentIndex) < _workingCopy.areas.size()
        && _workingCopy.areas[static_cast<std::size_t>(_currentIndex)].entrances.size() > 1
        && static_cast<std::size_t>(_currentSubIndex) < _workingCopy.areas[static_cast<std::size_t>(_currentIndex)].entrances.size();
    _removeEntranceButton->setEnabled(entranceSelected);
}

void FissionMapProjectDialog::addArea()
{
    commitCurrentPage();
    if (_workingCopy.maps.empty() || _workingCopy.areas.size() >= 1000) {
        return;
    }

    project::FissionWorldmapArea area;
    unsigned areaNumber = 1;
    for (;;) {
        const std::string suffix = std::to_string(areaNumber++);
        area.name = "AREA_" + suffix;
        const bool nameInUse = std::any_of(_workingCopy.areas.begin(), _workingCopy.areas.end(), [&area](const auto& existing) {
            return sameLookupName(existing.name, area.name);
        });
        if (!nameInUse) {
            area.displayName = "New Area " + suffix;
            break;
        }
    }

    std::string linkedMapName = _workingCopy.maps.front().lookupName;
    if (_currentKind == ItemKind::Map && _currentIndex >= 0
        && static_cast<std::size_t>(_currentIndex) < _workingCopy.maps.size()) {
        linkedMapName = _workingCopy.maps[static_cast<std::size_t>(_currentIndex)].lookupName;
    }

    project::FissionMapEntrance entrance;
    entrance.lookupName = std::move(linkedMapName);
    entrance.label = area.displayName;
    area.entrances.push_back(std::move(entrance));

    _workingCopy.areas.push_back(std::move(area));
    populateTree(ItemKind::Area, static_cast<int>(_workingCopy.areas.size() - 1));
}

void FissionMapProjectDialog::addEntrance()
{
    commitCurrentPage();
    if (_currentIndex < 0 || static_cast<std::size_t>(_currentIndex) >= _workingCopy.areas.size()
        || _workingCopy.maps.empty()) {
        return;
    }
    auto& area = _workingCopy.areas[static_cast<std::size_t>(_currentIndex)];
    if (area.entrances.size() >= 10) {
        QMessageBox::warning(this, tr("Entrance Limit Reached"), tr("FISSION supports at most 10 entrances per area."));
        return;
    }
    project::FissionMapEntrance entrance;
    entrance.lookupName = _workingCopy.maps.front().lookupName;
    entrance.label = area.displayName + " - " + _workingCopy.maps.front().lookupName;
    area.entrances.push_back(std::move(entrance));
    const int areaIndex = _currentIndex;
    const int entranceIndex = static_cast<int>(area.entrances.size() - 1);
    populateTree(ItemKind::Entrance, areaIndex, entranceIndex);
}

void FissionMapProjectDialog::removeEntrance()
{
    commitCurrentPage();
    if (_currentKind != ItemKind::Entrance || _currentIndex < 0 || _currentSubIndex < 0
        || static_cast<std::size_t>(_currentIndex) >= _workingCopy.areas.size()) {
        return;
    }
    auto& area = _workingCopy.areas[static_cast<std::size_t>(_currentIndex)];
    if (area.entrances.size() <= 1 || static_cast<std::size_t>(_currentSubIndex) >= area.entrances.size()) {
        return;
    }
    area.entrances.erase(area.entrances.begin() + _currentSubIndex);
    populateTree(ItemKind::Area, _currentIndex);
}

void FissionMapProjectDialog::acceptChanges()
{
    commitCurrentPage();
    const auto issues = project::validateFissionMapProject(_descriptor, _workingCopy);
    if (!issues.empty()) {
        QMessageBox::warning(this, tr("Invalid FISSION Map Project"),
            QString::fromStdString(issues.front().field + ": " + issues.front().message));
        return;
    }
    _updatedProject = _workingCopy;
    accept();
}

} // namespace geck
