#include <catch2/catch_test_macros.hpp>

#include "ui/dialogs/FissionMapProjectDialog.h"

#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

#include <QCheckBox>
#include <QComboBox>
#include <QLineEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QTreeWidget>
#include <QTreeWidgetItem>
#include <QTemporaryDir>

using namespace geck;

namespace {

project::ProjectDescriptor makeDescriptor()
{
    project::ProjectDescriptor descriptor;
    descriptor.projectId = "123e4567-e89b-42d3-a456-426614174000";
    descriptor.displayName = "My Town Mod";
    descriptor.internalName = "mytown";
    descriptor.target = project::TargetProfileId::FissionFallout2;
    return descriptor;
}

project::FissionMapProject makeMapProject()
{
    project::FissionMapProject mapProject;

    project::FissionMapDefinition firstMap;
    firstMap.lookupName = "MYMAP";
    firstMap.mapName = "mytown1";
    firstMap.elevationNames = { "Surface", "Upper Floor", "Basement" };
    mapProject.maps.push_back(firstMap);

    project::FissionMapDefinition secondMap;
    secondMap.lookupName = "MYMAP2";
    secondMap.mapName = "mytown2";
    secondMap.elevationNames = { "Second Surface", "Second Upper", "Second Basement" };
    mapProject.maps.push_back(secondMap);

    project::FissionWorldmapArea area;
    area.name = "MYAREA";
    area.displayName = "My Area";
    area.worldX = 400;
    area.worldY = 300;

    project::FissionMapEntrance entrance;
    entrance.lookupName = "MYMAP";
    entrance.label = "Main Gate";
    entrance.townX = 100;
    entrance.townY = 200;
    area.entrances.push_back(entrance);
    mapProject.areas.push_back(area);
    return mapProject;
}

void saveDialog(FissionMapProjectDialog& dialog)
{
    auto* button = dialog.findChild<QPushButton*>(QStringLiteral("saveFissionMapProjectButton"));
    REQUIRE(button != nullptr);
    button->click();
    CHECK(dialog.result() == QDialog::Accepted);
}

} // namespace

TEST_CASE("FISSION map project dialog edits map and area properties and preserves entrance links", "[qt][project][fission][map]")
{
    QTemporaryDir temporary;
    REQUIRE(temporary.isValid());
    const std::filesystem::path workspaceRoot(temporary.path().toStdString());
    std::filesystem::create_directories(workspaceRoot / "MAPS");
    FissionMapProjectDialog dialog(makeDescriptor(), makeMapProject(), workspaceRoot);
    auto* tree = dialog.findChild<QTreeWidget*>(QStringLiteral("fissionMapProjectTree"));
    auto* lookupName = dialog.findChild<QLineEdit*>(QStringLiteral("editFissionMapLookupName"));
    auto* mapFileName = dialog.findChild<QLineEdit*>(QStringLiteral("fissionMapFileName"));
    auto* areaName = dialog.findChild<QLineEdit*>(QStringLiteral("editFissionAreaName"));
    auto* areaDisplayName = dialog.findChild<QLineEdit*>(QStringLiteral("editFissionAreaDisplayName"));
    auto* areaWorldX = dialog.findChild<QSpinBox*>(QStringLiteral("editFissionAreaWorldX"));
    auto* areaStartOn = dialog.findChild<QCheckBox*>(QStringLiteral("editFissionAreaStartOn"));
    auto* areaLocked = dialog.findChild<QCheckBox*>(QStringLiteral("editFissionAreaLocked"));
    auto* areaSize = dialog.findChild<QComboBox*>(QStringLiteral("editFissionAreaSize"));
    auto* mapMusic = dialog.findChild<QLineEdit*>(QStringLiteral("editFissionMapMusic"));
    auto* mapSaved = dialog.findChild<QCheckBox*>(QStringLiteral("editFissionMapSaved"));
    auto* mapAutomap = dialog.findChild<QCheckBox*>(QStringLiteral("editFissionMapAutomap"));
    auto* elevationName = dialog.findChild<QLineEdit*>(QStringLiteral("editFissionMapElevation0"));
    auto* entranceLabel = dialog.findChild<QLineEdit*>(QStringLiteral("editFissionEntranceLabel"));
    REQUIRE(tree != nullptr);
    REQUIRE(lookupName != nullptr);
    REQUIRE(mapFileName != nullptr);
    REQUIRE(areaName != nullptr);
    REQUIRE(areaDisplayName != nullptr);
    REQUIRE(areaWorldX != nullptr);
    REQUIRE(areaStartOn != nullptr);
    REQUIRE(areaLocked != nullptr);
    REQUIRE(areaSize != nullptr);
    REQUIRE(mapMusic != nullptr);
    REQUIRE(mapSaved != nullptr);
    REQUIRE(mapAutomap != nullptr);
    REQUIRE(elevationName != nullptr);
    REQUIRE(entranceLabel != nullptr);

    REQUIRE(tree->topLevelItemCount() == 2);
    REQUIRE(tree->topLevelItem(0)->childCount() == 2);
    REQUIRE(tree->topLevelItem(0)->child(0)->childCount() == 2);
    CHECK(tree->topLevelItem(0)->child(0)->child(0)->text(0).contains("World-map area: My Area"));
    CHECK(tree->topLevelItem(0)->child(0)->child(1)->text(0).contains("Not placed on the world map"));
    CHECK(mapFileName->isReadOnly());

    tree->setCurrentItem(tree->topLevelItem(0)->child(0)->child(0));
    lookupName->setText(QStringLiteral("NEWLOOK"));
    mapMusic->setText(QStringLiteral("fs_town"));
    mapSaved->setChecked(false);
    mapAutomap->setChecked(false);
    elevationName->setText(QStringLiteral("Town Surface"));

    tree->setCurrentItem(tree->topLevelItem(1)->child(0));
    areaName->setText(QStringLiteral("NEWAREA"));
    areaDisplayName->setText(QStringLiteral("New Area Name"));
    areaWorldX->setValue(612);
    areaStartOn->setChecked(true);
    areaLocked->setChecked(true);
    areaSize->setCurrentIndex(areaSize->findData(static_cast<int>(project::FissionAreaSize::Large)));

    tree->setCurrentItem(tree->topLevelItem(1)->child(0)->child(0));
    entranceLabel->setText(QStringLiteral("New Main Gate"));
    saveDialog(dialog);

    const auto updated = dialog.takeUpdatedProject();
    REQUIRE(updated.has_value());
    CHECK(updated->maps[0].lookupName == "NEWLOOK");
    CHECK(updated->maps[0].mapName == "mytown1");
    CHECK_FALSE(updated->maps[0].saved);
    CHECK_FALSE(updated->maps[0].automap);
    CHECK(updated->maps[0].music == "fs_town");
    CHECK(updated->maps[0].elevationNames[0] == "Town Surface");
    CHECK(updated->areas[0].name == "NEWAREA");
    CHECK(updated->areas[0].displayName == "New Area Name");
    CHECK(updated->areas[0].worldX == 612);
    CHECK(updated->areas[0].startOn);
    CHECK(updated->areas[0].locked);
    CHECK(updated->areas[0].size == project::FissionAreaSize::Large);
    REQUIRE(updated->areas[0].entrances.size() == 1);
    CHECK(updated->areas[0].entrances[0].lookupName == "NEWLOOK");
    CHECK(updated->areas[0].entrances[0].label == "New Main Gate");
}

TEST_CASE("FISSION map project dialog can add and remove map entrances", "[qt][project][fission][map]")
{
    const auto descriptor = makeDescriptor();
    const auto initial = makeMapProject();
    QTemporaryDir temporary;
    REQUIRE(temporary.isValid());
    const std::filesystem::path workspaceRoot(temporary.path().toStdString());
    std::filesystem::create_directories(workspaceRoot / "MAPS");
    FissionMapProjectDialog dialog(descriptor, initial, workspaceRoot);
    auto* tree = dialog.findChild<QTreeWidget*>(QStringLiteral("fissionMapProjectTree"));
    auto* addButton = dialog.findChild<QPushButton*>(QStringLiteral("addFissionEntranceButton"));
    auto* removeButton = dialog.findChild<QPushButton*>(QStringLiteral("removeFissionEntranceButton"));
    auto* mapCombo = dialog.findChild<QComboBox*>(QStringLiteral("editFissionEntranceMap"));
    auto* entranceLabel = dialog.findChild<QLineEdit*>(QStringLiteral("editFissionEntranceLabel"));
    auto* entranceEnabled = dialog.findChild<QCheckBox*>(QStringLiteral("editFissionEntranceEnabled"));
    auto* entranceTownX = dialog.findChild<QSpinBox*>(QStringLiteral("editFissionEntranceTownX"));
    auto* entranceTownY = dialog.findChild<QSpinBox*>(QStringLiteral("editFissionEntranceTownY"));
    auto* entranceElevation = dialog.findChild<QComboBox*>(QStringLiteral("editFissionEntranceElevation"));
    auto* entranceTile = dialog.findChild<QSpinBox*>(QStringLiteral("editFissionEntranceTile"));
    auto* entranceRotation = dialog.findChild<QComboBox*>(QStringLiteral("editFissionEntranceRotation"));
    REQUIRE(tree != nullptr);
    REQUIRE(addButton != nullptr);
    REQUIRE(removeButton != nullptr);
    REQUIRE(mapCombo != nullptr);
    REQUIRE(entranceLabel != nullptr);
    REQUIRE(entranceEnabled != nullptr);
    REQUIRE(entranceTownX != nullptr);
    REQUIRE(entranceTownY != nullptr);
    REQUIRE(entranceElevation != nullptr);
    REQUIRE(entranceTile != nullptr);
    REQUIRE(entranceRotation != nullptr);

    tree->setCurrentItem(tree->topLevelItem(1)->child(0));
    REQUIRE(addButton->isEnabled());
    addButton->click();
    REQUIRE(tree->currentItem() != nullptr);
    CHECK(tree->currentItem()->text(0).contains("MYMAP"));

    const int secondMapIndex = mapCombo->findData(QStringLiteral("MYMAP2"));
    REQUIRE(secondMapIndex >= 0);
    mapCombo->setCurrentIndex(secondMapIndex);
    entranceLabel->setText(QStringLiteral("Back Entrance"));
    entranceEnabled->setChecked(false);
    entranceTownX->setValue(220);
    entranceTownY->setValue(330);
    entranceElevation->setCurrentIndex(entranceElevation->findData(2));
    entranceTile->setValue(123);
    entranceRotation->setCurrentIndex(entranceRotation->findData(6));
    saveDialog(dialog);

    auto updated = dialog.takeUpdatedProject();
    REQUIRE(updated.has_value());
    REQUIRE(updated->areas[0].entrances.size() == 2);
    CHECK(updated->areas[0].entrances[1].lookupName == "MYMAP2");
    CHECK(updated->areas[0].entrances[1].label == "Back Entrance");
    CHECK_FALSE(updated->areas[0].entrances[1].enabled);
    CHECK(updated->areas[0].entrances[1].townX == 220);
    CHECK(updated->areas[0].entrances[1].townY == 330);
    CHECK(updated->areas[0].entrances[1].elevation == 2);
    CHECK(updated->areas[0].entrances[1].tile == 123);
    CHECK(updated->areas[0].entrances[1].rotation == 6);

    FissionMapProjectDialog removeDialog(descriptor, *updated, workspaceRoot);
    auto* removeTree = removeDialog.findChild<QTreeWidget*>(QStringLiteral("fissionMapProjectTree"));
    auto* removeEntranceButton = removeDialog.findChild<QPushButton*>(QStringLiteral("removeFissionEntranceButton"));
    REQUIRE(removeTree != nullptr);
    REQUIRE(removeEntranceButton != nullptr);
    REQUIRE(removeTree->topLevelItem(1)->child(0)->childCount() == 2);
    removeTree->setCurrentItem(removeTree->topLevelItem(1)->child(0)->child(1));
    REQUIRE(removeEntranceButton->isEnabled());
    removeEntranceButton->click();
    saveDialog(removeDialog);

    const auto removed = removeDialog.takeUpdatedProject();
    REQUIRE(removed.has_value());
    REQUIRE(removed->areas[0].entrances.size() == 1);
    CHECK(removed->areas[0].entrances[0].lookupName == "MYMAP");
}


TEST_CASE("FISSION map project dialog lets a project map file be used by the mod without modifying it", "[qt][project][fission][map]")
{
    QTemporaryDir temporary;
    REQUIRE(temporary.isValid());
    const std::filesystem::path workspaceRoot(temporary.path().toStdString());
    const std::filesystem::path mapsDirectory = workspaceRoot / "MAPS";
    std::filesystem::create_directories(mapsDirectory);

    const std::filesystem::path existingMapPath = mapsDirectory / "legacy.map";
    {
        std::ofstream output(existingMapPath, std::ios::binary);
        REQUIRE(output.is_open());
        output << "existing map bytes";
    }

    const auto descriptor = makeDescriptor();
    const auto initial = makeMapProject();
    FissionMapProjectDialog dialog(descriptor, initial, workspaceRoot);

    auto* useMapButton = dialog.findChild<QPushButton*>(QStringLiteral("useExistingFissionMapButton"));
    auto* addAreaButton = dialog.findChild<QPushButton*>(QStringLiteral("addFissionWorldmapAreaButton"));
    auto* tree = dialog.findChild<QTreeWidget*>(QStringLiteral("fissionMapProjectTree"));
    REQUIRE(useMapButton != nullptr);
    CHECK(useMapButton->text() == QStringLiteral("Use This Map"));
    REQUIRE(addAreaButton != nullptr);
    REQUIRE(tree != nullptr);
    REQUIRE(tree->topLevelItemCount() == 2);
    REQUIRE(tree->topLevelItem(0)->childCount() == 2);
    CHECK(tree->topLevelItem(0)->child(0)->text(0).contains(QStringLiteral("Used by this mod")));
    CHECK(tree->topLevelItem(0)->child(1)->text(0).contains(QStringLiteral("Other map files in MAPS")));
    REQUIRE(tree->topLevelItem(0)->child(0)->childCount() == 2);
    REQUIRE(tree->topLevelItem(0)->child(1)->childCount() == 1);
    CHECK(tree->topLevelItem(0)->child(1)->child(0)->text(0).contains(QStringLiteral("legacy.map")));
    CHECK(tree->topLevelItem(0)->child(1)->child(0)->text(0).contains(QStringLiteral("Not yet used by this mod")));

    auto* availableMap = tree->topLevelItem(0)->child(1)->child(0);
    tree->setCurrentItem(availableMap);
    REQUIRE(useMapButton->isEnabled());
    useMapButton->click();

    REQUIRE(tree->topLevelItem(0)->child(0)->childCount() == 3);
    CHECK(tree->topLevelItem(0)->child(0)->child(2)->text(0).contains(QStringLiteral("LEGACY")));
    CHECK(tree->topLevelItem(0)->child(0)->child(2)->text(0).contains(QStringLiteral("Not placed on the world map")));
    CHECK(tree->topLevelItem(0)->child(1)->childCount() == 0);
    CHECK_FALSE(useMapButton->isEnabled());

    REQUIRE(addAreaButton->isEnabled());
    addAreaButton->click();
    REQUIRE(tree->topLevelItem(1)->childCount() == 2);
    CHECK(tree->topLevelItem(1)->child(1)->text(0).contains(QStringLiteral("New Area 1 (AREA_1)")));
    REQUIRE(tree->topLevelItem(1)->child(1)->childCount() == 1);
    CHECK(tree->topLevelItem(1)->child(1)->child(0)->text(0).contains(QStringLiteral("LEGACY")));

    saveDialog(dialog);
    const auto updated = dialog.takeUpdatedProject();
    REQUIRE(updated.has_value());
    REQUIRE(updated->maps.size() == 3);
    CHECK(updated->maps[2].mapName == "legacy");
    CHECK(updated->maps[2].lookupName == "LEGACY");
    CHECK(updated->maps[2].saved);
    CHECK(updated->maps[2].automap);
    CHECK(updated->maps[2].elevationNames[0] == "legacy - Surface");
    CHECK(updated->maps[2].elevationNames[1] == "legacy - Elevation 2");
    CHECK(updated->maps[2].elevationNames[2] == "legacy - Elevation 3");
    REQUIRE(updated->areas.size() == 2);
    CHECK(updated->areas[1].name == "AREA_1");
    CHECK(updated->areas[1].displayName == "New Area 1");
    REQUIRE(updated->areas[1].entrances.size() == 1);
    CHECK(updated->areas[1].entrances[0].lookupName == "LEGACY");

    std::ifstream input(existingMapPath, std::ios::binary);
    REQUIRE(input.is_open());
    const std::string contents((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
    CHECK(contents == "existing map bytes");
}
