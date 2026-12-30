#include <catch2/catch_test_macros.hpp>

#include "ui/dialogs/NewFissionMapDialog.h"

#include <QComboBox>
#include <QDialogButtonBox>
#include <QLineEdit>
#include <QPushButton>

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

void acceptDialog(NewFissionMapDialog& dialog)
{
    auto* button = dialog.findChild<QPushButton*>(QStringLiteral("createFissionMapButton"));
    REQUIRE(button != nullptr);
    button->click();
    CHECK(dialog.result() == QDialog::Accepted);
}

} // namespace

TEST_CASE("New FISSION map dialog creates a map with a new world-map area", "[qt][project][fission][map]")
{
    NewFissionMapDialog dialog(makeDescriptor(), {});
    auto* mapName = dialog.findChild<QLineEdit*>(QStringLiteral("mapFileName"));
    auto* lookupName = dialog.findChild<QLineEdit*>(QStringLiteral("mapLookupName"));
    auto* areaMode = dialog.findChild<QComboBox*>(QStringLiteral("worldAreaMode"));
    REQUIRE(mapName != nullptr);
    REQUIRE(lookupName != nullptr);
    REQUIRE(areaMode != nullptr);
    CHECK(mapName->text() == "mytown");
    CHECK(lookupName->text() == "MYTOWN");
    CHECK(areaMode->currentData().toInt() == 1);

    acceptDialog(dialog);
    const auto request = dialog.takeRequest();
    REQUIRE(request.has_value());
    CHECK(request->map.mapName == "mytown");
    CHECK(request->map.lookupName == "MYTOWN");
    CHECK(request->map.elevationNames[0] == "My Town Mod - Surface");
    REQUIRE(request->newArea.has_value());
    CHECK(request->newArea->name == "MYTOWN");
    REQUIRE(request->newArea->entrances.size() == 1);
    CHECK(request->newArea->entrances.front().lookupName == "MYTOWN");
}

TEST_CASE("New FISSION map dialog can add an entrance to an existing world-map area", "[qt][project][fission][map]")
{
    project::FissionMapProject existing;
    project::FissionMapDefinition oldMap;
    oldMap.lookupName = "OLDMAP";
    oldMap.mapName = "oldmap";
    oldMap.elevationNames = { "Old Surface", "Old Elevation 2", "Old Elevation 3" };
    existing.maps.push_back(oldMap);

    project::FissionWorldmapArea oldArea;
    oldArea.name = "MYAREA";
    oldArea.displayName = "My Area";
    project::FissionMapEntrance oldEntrance;
    oldEntrance.lookupName = "OLDMAP";
    oldEntrance.label = "Old Entrance";
    oldArea.entrances.push_back(oldEntrance);
    existing.areas.push_back(oldArea);

    NewFissionMapDialog dialog(makeDescriptor(), existing);
    auto* areaMode = dialog.findChild<QComboBox*>(QStringLiteral("worldAreaMode"));
    REQUIRE(areaMode != nullptr);
    const int existingMode = areaMode->findData(2);
    REQUIRE(existingMode >= 0);
    areaMode->setCurrentIndex(existingMode);

    acceptDialog(dialog);
    const auto request = dialog.takeRequest();
    REQUIRE(request.has_value());
    CHECK_FALSE(request->newArea.has_value());
    REQUIRE(request->existingAreaIndex.has_value());
    CHECK(*request->existingAreaIndex == 0);
    REQUIRE(request->entrance.has_value());
    CHECK(request->entrance->lookupName == request->map.lookupName);
}
