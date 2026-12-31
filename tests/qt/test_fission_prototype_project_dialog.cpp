#include <catch2/catch_test_macros.hpp>

#include "ui/dialogs/FissionPrototypeProjectDialog.h"
#include "ui/panels/ObjectPalettePanel.h"
#include "ui/widgets/ProCommonFieldsWidget.h"
#include "ui/widgets/ProInfoPanelWidget.h"
#include "ui/widgets/pro/ProTileWidget.h"
#include "fission/FissionIds.h"
#include "format/pro/Pro.h"
#include "writer/pro/ProWriter.h"
#include "util/FalloutEngineEnums.h"

#include <QPushButton>
#include <QSpinBox>
#include <QLineEdit>
#include <QTemporaryDir>
#include <QTreeWidget>

#include <array>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>

#include "project/Project.h"
#include "resource/GameResources.h"

using namespace geck;

namespace {

project::ProjectDescriptor makeDescriptor()
{
    project::ProjectDescriptor descriptor;
    descriptor.projectId = "123e4567-e89b-42d3-a456-426614174000";
    descriptor.displayName = "Object Test Mod";
    descriptor.internalName = "object_test";
    descriptor.target = project::TargetProfileId::FissionFallout2;
    return descriptor;
}

void mountMaterialMessages(resource::GameResources& resources, const std::filesystem::path& root)
{
    static constexpr std::array<const char*, 8> materialNames = {
        "Glass", "Metal", "Plastic", "Wood", "Dirt", "Stone", "Cement", "Leather"
    };

    const std::filesystem::path messagePath = root / "text/english/game/proto.msg";
    std::filesystem::create_directories(messagePath.parent_path());
    std::ofstream messages(messagePath, std::ios::binary);
    REQUIRE(messages.is_open());
    for (std::size_t index = 0; index < materialNames.size(); ++index) {
        const auto material = static_cast<fallout::MaterialType>(index);
        messages << '{' << fallout::protoMessageId(material) << "}{}{"
                 << materialNames[index] << "}\n";
    }
    REQUIRE(messages.good());
    messages.close();

    resources.files().addDataPath(root);
}

} // namespace

TEST_CASE("FISSION object project dialog presents a simple project object workflow", "[qt][project][fission][objects]")
{
    QTemporaryDir temporary;
    REQUIRE(temporary.isValid());

    const std::filesystem::path workspaceRoot =
        std::filesystem::path(temporary.path().toStdString()) / "ObjectTestProject";
    project::Project project = project::Project::create(makeDescriptor(), workspaceRoot);
    std::string error;
    REQUIRE(project.createWorkspace(&error));

    resource::GameResources resources;
    FissionPrototypeProjectDialog dialog(project, {}, resources);

    auto* tree = dialog.findChild<QTreeWidget*>(QStringLiteral("fissionObjectTree"));
    auto* newButton = dialog.findChild<QPushButton*>(QStringLiteral("newFissionObjectButton"));
    auto* editProperties = dialog.findChild<QPushButton*>(QStringLiteral("editFissionObjectPropertiesButton"));
    auto* editText = dialog.findChild<QPushButton*>(QStringLiteral("editFissionObjectTextButton"));
    REQUIRE(tree != nullptr);
    REQUIRE(newButton != nullptr);
    REQUIRE(editProperties != nullptr);
    REQUIRE(editText != nullptr);

    CHECK(tree->columnCount() == 4);
    CHECK(tree->topLevelItemCount() == 0);
    CHECK(newButton->text() == QStringLiteral("New Object..."));
    CHECK(editProperties->text() == QStringLiteral("Edit Properties..."));
    CHECK(editText->text() == QStringLiteral("Edit Name and Description..."));
    CHECK_FALSE(editProperties->isEnabled());
    CHECK_FALSE(editText->isEnabled());
    CHECK_FALSE(dialog.changed());
}



TEST_CASE("FISSION object project dialog shows deliberately omitted script dependencies", "[qt][project][fission][objects][scripts]")
{
    QTemporaryDir temporary;
    REQUIRE(temporary.isValid());

    const std::filesystem::path workspaceRoot =
        std::filesystem::path(temporary.path().toStdString()) / "ObjectScriptOmissionProject";
    project::Project project = project::Project::create(makeDescriptor(), workspaceRoot);
    std::string error;
    REQUIRE(project.createWorkspace(&error));

    project::FissionProtoProject protoProject;
    project::FissionProtoDefinition definition;
    definition.type = project::FissionProtoType::Item;
    definition.protoName = "scripted_item";
    definition.displayName = "Scripted Item";
    definition.omittedScript = project::FissionProtoScriptOmission{
        47, "mcrat", true, "SSL source found, but target resource references are not yet remapped." };
    protoProject.prototypes.push_back(definition);

    resource::GameResources resources;
    FissionPrototypeProjectDialog dialog(project, protoProject, resources);
    auto* tree = dialog.findChild<QTreeWidget*>(QStringLiteral("fissionObjectTree"));
    REQUIRE(tree != nullptr);
    REQUIRE(tree->columnCount() == 4);
    REQUIRE(tree->topLevelItemCount() == 1);

    const QTreeWidgetItem* item = tree->topLevelItem(0);
    REQUIRE(item != nullptr);
    CHECK(item->text(3) == QStringLiteral("Omitted: mcrat"));
    CHECK(item->toolTip(3).contains(QStringLiteral("source index 47")));
    CHECK(item->toolTip(3).contains(QStringLiteral("SSL source found")));
}

TEST_CASE("Object palette includes objects authored by the active FISSION project", "[qt][project][fission][objects][palette]")
{
    QTemporaryDir temporary;
    REQUIRE(temporary.isValid());
    const std::filesystem::path root(temporary.path().toStdString());

    const std::filesystem::path listPath = root / "proto/items/items_object_test.lst";
    std::filesystem::create_directories(listPath.parent_path());
    {
        std::ofstream list(listPath, std::ios::binary);
        REQUIRE(list.is_open());
        list << "test_plasma_rifle\n";
        REQUIRE(list.good());
    }

    const std::filesystem::path messagePath = root / "text/english/game/pro_item_object_test.msg";
    std::filesystem::create_directories(messagePath.parent_path());
    {
        std::ofstream messages(messagePath, std::ios::binary);
        REQUIRE(messages.is_open());
        messages << "{0}{}{Test Plasma Rifle}\n{1}{}{A test weapon.}\n";
        REQUIRE(messages.good());
    }

    const std::filesystem::path protoPath = root / "proto/items/test_plasma_rifle.pro";
    std::filesystem::create_directories(protoPath.parent_path());
    Pro proto(protoPath);
    const uint32_t pid = fission::makeProtoPid("object_test", "test_plasma_rifle", Pro::OBJECT_TYPE::ITEM);
    proto.header.PID = static_cast<int32_t>(pid);
    proto.header.message_id = fission::makeMessageBlockBaseId(
        fission::MessageBlockType::PROTO, "object_test", "item");
    proto.setObjectSubtypeId(static_cast<unsigned int>(Pro::ITEM_TYPE::WEAPON));
    ProWriter writer;
    writer.openFile(protoPath);
    REQUIRE(writer.write(proto));

    resource::GameResources resources;
    mountMaterialMessages(resources, root);

    ObjectPalettePanel palette(resources);
    palette.setProjectContext(root, QStringLiteral("object_test"));
    palette.loadObjects();

    const ObjectInfo* object = palette.getObjectInfo(0, ObjectCategory::ITEMS);
    REQUIRE(object != nullptr);
    REQUIRE(object->pro != nullptr);
    CHECK(object->proFileName == QStringLiteral("test_plasma_rifle.pro"));
    CHECK(object->displayName == QStringLiteral("Test Plasma Rifle"));
    CHECK(static_cast<uint32_t>(object->pro->header.PID) == pid);
    CHECK(object->resources == &resources);
    CHECK(object->projectOwned);
    const std::filesystem::path reportedSourcePath(object->sourcePath.toStdString());
    std::error_code sourcePathError;
    CHECK(std::filesystem::equivalent(reportedSourcePath, protoPath, sourcePathError));

    const auto revealed = palette.revealProto(pid);
    REQUIRE(revealed.has_value());
    CHECK(revealed->first == 0);
    CHECK(revealed->second == ObjectCategory::ITEMS);
    auto* search = palette.findChild<QLineEdit*>();
    REQUIRE(search != nullptr);
    CHECK(search->text() == QStringLiteral("Test Plasma Rifle"));
}


TEST_CASE("Tile PRO editing preserves the FISSION tile script ID", "[qt][project][fission][objects][tile]")
{
    QTemporaryDir temporary;
    REQUIRE(temporary.isValid());

    resource::GameResources resources;
    mountMaterialMessages(resources, temporary.path().toStdString());
    auto tile = std::make_shared<Pro>(std::filesystem::path(temporary.path().toStdString()) / "test_tile.pro");
    tile->header.PID = static_cast<int32_t>(
        fission::makeProtoPid("object_test", "test_tile", Pro::OBJECT_TYPE::TILE));
    tile->header.flags = 37;

    ProCommonFieldsWidget commonFields(resources);
    commonFields.loadFromPro(tile);
    commonFields.saveToPro(tile);

    CHECK(tile->header.flags == 37);
}


TEST_CASE("FISSION project object properties hide generated identity controls", "[qt][project][fission][objects][ui]")
{
    QTemporaryDir temporary;
    REQUIRE(temporary.isValid());

    ProInfoPanelWidget infoPanel;
    infoPanel.setProjectObjectMode(true);

    auto* identityFields = infoPanel.findChild<QWidget*>(QStringLiteral("prototypeIdentityFields"));
    auto* editMessages = infoPanel.findChild<QPushButton*>(QStringLiteral("editPrototypeMessageButton"));
    REQUIRE(identityFields != nullptr);
    REQUIRE(editMessages != nullptr);
    CHECK(identityFields->isHidden());
    CHECK(editMessages->isHidden());
}


TEST_CASE("FISSION project tile properties expose and preserve the tile script ID", "[qt][project][fission][objects][tile]")
{
    QTemporaryDir temporary;
    REQUIRE(temporary.isValid());

    resource::GameResources resources;
    mountMaterialMessages(resources, temporary.path().toStdString());
    auto tile = std::make_shared<Pro>(std::filesystem::path(temporary.path().toStdString()) / "test_tile.pro");
    tile->header.PID = static_cast<int32_t>(
        fission::makeProtoPid("object_test", "test_tile", Pro::OBJECT_TYPE::TILE));
    tile->header.flags = 37;

    ProTileWidget tileWidget(resources);
    tileWidget.setFissionProjectMode(true);
    tileWidget.loadFromPro(tile);

    auto* scriptId = tileWidget.findChild<QSpinBox*>(QStringLiteral("fissionTileScriptId"));
    REQUIRE(scriptId != nullptr);
    CHECK_FALSE(scriptId->isHidden());
    CHECK(scriptId->value() == 37);

    scriptId->setValue(42);
    tileWidget.saveToPro(tile);
    CHECK(tile->header.flags == 42);
}
