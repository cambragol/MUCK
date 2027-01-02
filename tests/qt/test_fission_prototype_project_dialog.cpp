#include <catch2/catch_test_macros.hpp>

#include "ui/dialogs/FissionPrototypeProjectDialog.h"
#include "ui/dialogs/ScriptSelectorDialog.h"
#include "ui/panels/ObjectPalettePanel.h"
#include "ui/widgets/ProCommonFieldsWidget.h"
#include "ui/widgets/ProInfoPanelWidget.h"
#include "ui/widgets/pro/ProTileWidget.h"
#include "fission/FissionIds.h"
#include "fission/FissionAiRegistry.h"
#include "format/pro/Pro.h"
#include "format/map/MapScript.h"
#include "reader/pro/ProReader.h"
#include "writer/pro/ProWriter.h"
#include "util/FalloutEngineEnums.h"

#include <QPushButton>
#include <QCheckBox>
#include <QComboBox>
#include <QInputDialog>
#include <QApplication>
#include <QDialog>
#include <QTableWidget>
#include <QTimer>
#include <QSpinBox>
#include <QLineEdit>
#include <QLabel>
#include <QTemporaryDir>
#include <QTreeWidget>

#include <array>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>

#include "project/Project.h"
#include "project/FissionProtoProjectStore.h"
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

std::string aiPacketSection(const std::string& name, bool includePacketNum)
{
    std::string text = "[" + name + "]\n";
    if (includePacketNum) {
        text += "packet_num=12\n";
    }
    text +=
        "max_dist=10\n"
        "min_to_hit=20\n"
        "min_hp=30\n"
        "aggression=4\n"
        "secondary_freq=5\n"
        "called_freq=6\n"
        "font=101\n"
        "color=2\n"
        "outline_color=3\n"
        "chance=75\n"
        "run_start=1\n"
        "run_end=2\n"
        "move_start=3\n"
        "move_end=4\n"
        "attack_start=5\n"
        "attack_end=6\n"
        "miss_start=7\n"
        "miss_end=8\n"
        "hit_head_start=9\n"
        "hit_head_end=10\n"
        "hit_left_arm_start=11\n"
        "hit_left_arm_end=12\n"
        "hit_right_arm_start=13\n"
        "hit_right_arm_end=14\n"
        "hit_torso_start=15\n"
        "hit_torso_end=16\n"
        "hit_right_leg_start=17\n"
        "hit_right_leg_end=18\n"
        "hit_left_leg_start=19\n"
        "hit_left_leg_end=20\n"
        "hit_eyes_start=21\n"
        "hit_eyes_end=22\n"
        "hit_groin_start=23\n"
        "hit_groin_end=24\n"
        "disposition=aggressive\n"
        "run_away_mode=never\n"
        "area_attack_mode=sometimes\n"
        "best_weapon=ranged\n"
        "distance=snipe\n";
    return text;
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
    auto* assignScript = dialog.findChild<QPushButton*>(QStringLiteral("assignFissionObjectScriptButton"));
    auto* clearScript = dialog.findChild<QPushButton*>(QStringLiteral("clearFissionObjectScriptButton"));
    auto* manageAi = dialog.findChild<QPushButton*>(QStringLiteral("manageFissionAiPacketsButton"));
    auto* assignAi = dialog.findChild<QPushButton*>(QStringLiteral("assignFissionObjectAiPacketButton"));
    auto* clearAi = dialog.findChild<QPushButton*>(QStringLiteral("clearFissionObjectAiPacketButton"));
    REQUIRE(tree != nullptr);
    REQUIRE(newButton != nullptr);
    REQUIRE(editProperties != nullptr);
    REQUIRE(editText != nullptr);
    REQUIRE(assignScript != nullptr);
    REQUIRE(clearScript != nullptr);
    REQUIRE(manageAi != nullptr);
    REQUIRE(assignAi != nullptr);
    REQUIRE(clearAi != nullptr);

    CHECK(tree->columnCount() == 5);
    CHECK(tree->topLevelItemCount() == 0);
    CHECK(newButton->text() == QStringLiteral("New Object..."));
    CHECK(editProperties->text() == QStringLiteral("Edit Properties..."));
    CHECK(editText->text() == QStringLiteral("Edit Name and Description..."));
    CHECK_FALSE(editProperties->isEnabled());
    CHECK_FALSE(editText->isEnabled());
    CHECK_FALSE(assignScript->isEnabled());
    CHECK_FALSE(clearScript->isEnabled());
    CHECK(manageAi->isEnabled());
    CHECK_FALSE(assignAi->isEnabled());
    CHECK_FALSE(clearAi->isEnabled());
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
    REQUIRE(tree->columnCount() == 5);
    REQUIRE(tree->topLevelItemCount() == 1);

    const QTreeWidgetItem* item = tree->topLevelItem(0);
    REQUIRE(item != nullptr);
    CHECK(item->text(3) == QStringLiteral("Omitted: mcrat"));
    CHECK(item->toolTip(3).contains(QStringLiteral("source index 47")));
    CHECK(item->toolTip(3).contains(QStringLiteral("SSL source found")));
}


TEST_CASE("FISSION object project dialog assigns and clears registered scripts", "[qt][project][fission][objects][scripts]")
{
    QTemporaryDir temporary;
    REQUIRE(temporary.isValid());
    const std::filesystem::path root(temporary.path().toStdString());

    const std::filesystem::path targetRoot = root / "Target";
    const std::filesystem::path dependencyRoot = root / "Dependency";
    const std::filesystem::path vanillaList = targetRoot / "scripts/scripts.lst";
    const std::filesystem::path dependencyList = dependencyRoot / "scripts/scripts_dependency.lst";
    std::filesystem::create_directories(vanillaList.parent_path());
    std::filesystem::create_directories(dependencyList.parent_path());
    {
        std::ofstream vanilla(vanillaList, std::ios::binary);
        REQUIRE(vanilla.is_open());
        vanilla << "vanilla.int\n";
        REQUIRE(vanilla.good());
    }
    {
        std::ofstream dependencyScripts(dependencyList, std::ios::binary);
        REQUIRE(dependencyScripts.is_open());
        dependencyScripts << "dep_script.int # Dependency test script # local_vars=0\n";
        REQUIRE(dependencyScripts.good());
    }

    project::Project project = project::Project::create(makeDescriptor(), root / "ObjectScriptProject");
    std::string error;
    REQUIRE(project.createWorkspace(&error));
    const std::filesystem::path projectList =
        project.workspace().rootPath() / "scripts/scripts_object_test.lst";
    std::filesystem::create_directories(projectList.parent_path());
    {
        std::ofstream projectScripts(projectList, std::ios::binary);
        REQUIRE(projectScripts.is_open());
        projectScripts << "proj_script.int # Project test script # local_vars=0\n";
        REQUIRE(projectScripts.good());
    }

    project::FissionProtoProject protoProject;
    project::FissionProtoDefinition definition;
    definition.type = project::FissionProtoType::Item;
    definition.protoName = "scripted_item";
    definition.displayName = "Scripted Item";
    definition.description = "An item with an assigned script.";
    protoProject.prototypes.push_back(definition);

    const auto relativeProtoPath = project::fissionProtoRelativePath(
        project::FissionProtoType::Item, definition.protoName);
    REQUIRE(relativeProtoPath.has_value());
    const auto protoPath = project.workspace().resolveContentPath(*relativeProtoPath);
    REQUIRE(protoPath.has_value());
    std::filesystem::create_directories(protoPath->parent_path());
    Pro proto(*protoPath);
    proto.header.PID = static_cast<int32_t>(fission::makeProtoPid(
        "object_test", definition.protoName, Pro::OBJECT_TYPE::ITEM));
    proto.header.message_id = fission::makeMessageBlockBaseId(
        fission::MessageBlockType::PROTO, "object_test", "item");
    proto.commonItemData.SID = MapScript::NONE;
    ProWriter protoWriter;
    protoWriter.openFile(*protoPath);
    REQUIRE(protoWriter.write(proto));
    REQUIRE(project::FissionProtoProjectStore::save(project, protoProject, &error));

    resource::GameResources resources;
    resources.files().addDataPath(targetRoot);
    resources.files().addDataPath(dependencyRoot);
    resources.files().addDataPath(project.workspace().rootPath());
    const auto dependencyScript = resources.fissionScriptByName("dep_script");
    const auto projectScript = resources.fissionScriptByName("proj_script");
    const auto vanillaScript = resources.fissionScriptByName("vanilla");
    REQUIRE(dependencyScript.has_value());
    REQUIRE(projectScript.has_value());
    REQUIRE(vanillaScript.has_value());

    const auto selectorEntries = ScriptSelectorDialog::buildEntries(resources);
    bool hasVanillaScript = false;
    bool hasDependencyScript = false;
    bool hasProjectScript = false;
    for (const auto& entry : selectorEntries) {
        hasVanillaScript = hasVanillaScript || entry.filename == "vanilla.int";
        hasDependencyScript = hasDependencyScript || entry.filename == "dep_script.int";
        hasProjectScript = hasProjectScript || entry.filename == "proj_script.int";
    }
    CHECK(hasVanillaScript);
    CHECK(hasDependencyScript);
    CHECK(hasProjectScript);

    FissionPrototypeProjectDialog dialog(project, protoProject, resources);
    auto* tree = dialog.findChild<QTreeWidget*>(QStringLiteral("fissionObjectTree"));
    auto* assignButton = dialog.findChild<QPushButton*>(QStringLiteral("assignFissionObjectScriptButton"));
    auto* clearButton = dialog.findChild<QPushButton*>(QStringLiteral("clearFissionObjectScriptButton"));
    REQUIRE(tree != nullptr);
    REQUIRE(assignButton != nullptr);
    REQUIRE(clearButton != nullptr);
    REQUIRE(tree->topLevelItemCount() == 1);
    tree->setCurrentItem(tree->topLevelItem(0));
    CHECK(assignButton->isEnabled());
    CHECK_FALSE(clearButton->isEnabled());

    bool selectorFound = false;
    QTimer::singleShot(0, [&] {
        auto* selector = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if (selector == nullptr) {
            return;
        }
        auto* table = selector->findChild<QTableWidget*>();
        if (table == nullptr) {
            return;
        }
        for (int row = 0; row < table->rowCount(); ++row) {
            const QTableWidgetItem* indexItem = table->item(row, 0);
            if (indexItem != nullptr && indexItem->data(Qt::DisplayRole).toInt() == projectScript->index) {
                table->setCurrentCell(row, 0);
                table->selectRow(row);
                selectorFound = true;
                selector->accept();
                return;
            }
        }
    });
    assignButton->click();
    CHECK(selectorFound);
    CHECK(dialog.changed());
    CHECK(tree->topLevelItem(0)->text(3) == QStringLiteral("proj_script"));
    CHECK(clearButton->isEnabled());

    ProReader protoReader;
    auto savedProto = protoReader.openFile(*protoPath);
    REQUIRE(savedProto != nullptr);
    CHECK(savedProto->commonItemData.SID == static_cast<uint32_t>(projectScript->index));
    auto saved = project::FissionProtoProjectStore::load(project, &error);
    REQUIRE(saved.has_value());
    REQUIRE(saved->prototypes.size() == 1);
    CHECK_FALSE(saved->prototypes[0].legacyProperties.script.has_value());
    const auto generatedListPath = project.workspace().resolveContentPath("proto/items/items_object_test.lst");
    REQUIRE(generatedListPath.has_value());
    std::ifstream generatedList(*generatedListPath, std::ios::binary);
    REQUIRE(generatedList.is_open());
    const std::string generatedListText{ std::istreambuf_iterator<char>(generatedList), std::istreambuf_iterator<char>() };
    CHECK(generatedListText == "scripted_item\n");

    clearButton->click();
    CHECK_FALSE(clearButton->isEnabled());
    CHECK(tree->topLevelItem(0)->text(3) == QStringLiteral("None"));

    savedProto = protoReader.openFile(*protoPath);
    REQUIRE(savedProto != nullptr);
    CHECK(savedProto->commonItemData.SID == MapScript::NONE);
    saved = project::FissionProtoProjectStore::load(project, &error);
    REQUIRE(saved.has_value());
    REQUIRE(saved->prototypes.size() == 1);
    CHECK_FALSE(saved->prototypes[0].legacyProperties.script.has_value());
    std::ifstream clearedList(*generatedListPath, std::ios::binary);
    REQUIRE(clearedList.is_open());
    const std::string clearedListText{ std::istreambuf_iterator<char>(clearedList), std::istreambuf_iterator<char>() };
    CHECK(clearedListText.find("script=") == std::string::npos);
}

TEST_CASE("FISSION object project dialog migrates legacy list properties into native PRO fields", "[qt][project][fission][objects][migration]")
{
    QTemporaryDir temporary;
    REQUIRE(temporary.isValid());
    const std::filesystem::path root(temporary.path().toStdString());

    project::Project project = project::Project::create(makeDescriptor(), root / "LegacyMigrationProject");
    std::string error;
    REQUIRE(project.createWorkspace(&error));

    project::FissionProtoDefinition definition;
    definition.type = project::FissionProtoType::Critter;
    definition.protoName = "legacy_guard";
    definition.displayName = "Legacy Guard";
    definition.description = "A prototype created by an older MUCK version.";
    const auto relativeProtoPath = project::fissionProtoRelativePath(definition.type, definition.protoName);
    REQUIRE(relativeProtoPath.has_value());
    const auto protoPath = project.workspace().resolveContentPath(*relativeProtoPath);
    REQUIRE(protoPath.has_value());
    std::filesystem::create_directories(protoPath->parent_path());

    Pro proto(*protoPath);
    proto.header.PID = static_cast<int32_t>(fission::makeProtoPid(
        "object_test", definition.protoName, Pro::OBJECT_TYPE::CRITTER));
    proto.header.message_id = fission::makeMessageBlockBaseId(
        fission::MessageBlockType::PROTO, "object_test", "crit");
    proto.commonItemData.SID = MapScript::NONE;
    ProWriter protoWriter;
    protoWriter.openFile(*protoPath);
    REQUIRE(protoWriter.write(proto));

    const std::filesystem::path metadataPath = project.workspace().rootPath() / ".muck/fission_proto_project.json";
    std::filesystem::create_directories(metadataPath.parent_path());
    {
        std::ofstream metadata(metadataPath, std::ios::binary);
        REQUIRE(metadata.is_open());
        metadata << R"({"format":"muck-fission-proto-project","schemaVersion":3,"prototypes":[{"type":1,"protoName":"legacy_guard","displayName":"Legacy Guard","description":"A prototype created by an older MUCK version.","overrides":{"fid":null,"inventoryFid":null,"aiPacket":4321,"script":8,"maleFid":null,"femaleFid":null}}]})";
        REQUIRE(metadata.good());
    }

    auto legacyProject = project::FissionProtoProjectStore::load(project, &error);
    REQUIRE(legacyProject.has_value());
    REQUIRE(legacyProject->prototypes.size() == 1);
    REQUIRE(legacyProject->prototypes.front().legacyProperties.script.has_value());
    REQUIRE(legacyProject->prototypes.front().legacyProperties.aiPacket.has_value());
    CHECK(*legacyProject->prototypes.front().legacyProperties.script == 8);
    CHECK(*legacyProject->prototypes.front().legacyProperties.aiPacket == 4321);
    resource::GameResources resources;
    FissionPrototypeProjectDialog dialog(project, *legacyProject, resources);
    ProReader protoReader;
    const auto migratedProto = protoReader.openFile(*protoPath);
    REQUIRE(migratedProto != nullptr);
    CHECK(migratedProto->commonItemData.SID == 7U);
    CHECK(migratedProto->critterData.aiPacket == 4321U);

    std::ifstream migratedMetadata(metadataPath, std::ios::binary);
    REQUIRE(migratedMetadata.is_open());
    const std::string metadataText{ std::istreambuf_iterator<char>(migratedMetadata), std::istreambuf_iterator<char>() };
    CHECK(metadataText.find("\"schemaVersion\": 4") != std::string::npos);
    CHECK(metadataText.find("\"overrides\"") == std::string::npos);
    const auto migratedProject = project::FissionProtoProjectStore::load(project, &error);
    REQUIRE(migratedProject.has_value());
    CHECK_FALSE(migratedProject->needsLegacyMigration);
    CHECK_FALSE(migratedProject->prototypes.front().legacyProperties.script.has_value());
    CHECK_FALSE(migratedProject->prototypes.front().legacyProperties.aiPacket.has_value());

    const auto listPath = project.workspace().resolveContentPath("proto/critters/critters_object_test.lst");
    REQUIRE(listPath.has_value());
    std::ifstream list(*listPath, std::ios::binary);
    REQUIRE(list.is_open());
    const std::string listText{ std::istreambuf_iterator<char>(list), std::istreambuf_iterator<char>() };
    CHECK(listText == "legacy_guard\n");
    CHECK(dialog.changed());
}

TEST_CASE("FISSION object project dialog assigns and clears combat AI packets", "[qt][project][fission][objects][ai]")
{
    QTemporaryDir temporary;
    REQUIRE(temporary.isValid());
    const std::filesystem::path root(temporary.path().toStdString());
    const std::filesystem::path targetRoot = root / "Target";
    const std::filesystem::path vanillaAiPath = targetRoot / "data/ai.txt";
    std::filesystem::create_directories(vanillaAiPath.parent_path());
    {
        std::ofstream vanillaAi(vanillaAiPath, std::ios::binary);
        REQUIRE(vanillaAi.is_open());
        vanillaAi << aiPacketSection("Vanilla Guard", true);
        REQUIRE(vanillaAi.good());
    }

    project::Project project = project::Project::create(makeDescriptor(), root / "ObjectAiProject");
    std::string error;
    REQUIRE(project.createWorkspace(&error));

    const std::filesystem::path projectAiPath = project.workspace().rootPath() / "data/ai_object_test.txt";
    std::filesystem::create_directories(projectAiPath.parent_path());
    {
        std::ofstream projectAi(projectAiPath, std::ios::binary);
        REQUIRE(projectAi.is_open());
        projectAi << aiPacketSection("Custom Guard", false);
        REQUIRE(projectAi.good());
    }

    project::FissionProtoProject protoProject;
    project::FissionProtoDefinition definition;
    definition.type = project::FissionProtoType::Critter;
    definition.protoName = "custom_guard";
    definition.displayName = "Custom Guard";
    definition.description = "A project-owned critter.";
    protoProject.prototypes.push_back(definition);

    const auto relativeProtoPath = project::fissionProtoRelativePath(
        project::FissionProtoType::Critter, definition.protoName);
    REQUIRE(relativeProtoPath.has_value());
    const auto protoPath = project.workspace().resolveContentPath(*relativeProtoPath);
    REQUIRE(protoPath.has_value());
    std::filesystem::create_directories(protoPath->parent_path());
    Pro proto(*protoPath);
    proto.header.PID = static_cast<int32_t>(fission::makeProtoPid(
        "object_test", definition.protoName, Pro::OBJECT_TYPE::CRITTER));
    proto.header.message_id = fission::makeMessageBlockBaseId(
        fission::MessageBlockType::PROTO, "object_test", "crit");
    proto.commonItemData.SID = MapScript::NONE;
    ProWriter protoWriter;
    protoWriter.openFile(*protoPath);
    REQUIRE(protoWriter.write(proto));
    // The direct-PRO authoring workflow does not create project metadata as a
    // side effect of assigning an AI packet. Seed the prototype list first, as
    // the normal object-creation workflow does.
    REQUIRE(project::FissionProtoProjectStore::save(project, protoProject, &error));

    resource::GameResources resources;
    resources.files().addDataPath(targetRoot);
    resources.files().addDataPath(project.workspace().rootPath());
    const int expectedPacket = fission::makeCombatAiPacketNumber("object_test", "Custom Guard");
    const auto registeredPacket = resources.fissionAiPacket(expectedPacket);
    REQUIRE(registeredPacket.has_value());
    CHECK(registeredPacket->packet.name == "Custom Guard");

    FissionPrototypeProjectDialog dialog(project, protoProject, resources);
    auto* tree = dialog.findChild<QTreeWidget*>(QStringLiteral("fissionObjectTree"));
    auto* assignButton = dialog.findChild<QPushButton*>(QStringLiteral("assignFissionObjectAiPacketButton"));
    auto* clearButton = dialog.findChild<QPushButton*>(QStringLiteral("clearFissionObjectAiPacketButton"));
    REQUIRE(tree != nullptr);
    REQUIRE(assignButton != nullptr);
    REQUIRE(clearButton != nullptr);
    REQUIRE(tree->topLevelItemCount() == 1);
    tree->setCurrentItem(tree->topLevelItem(0));
    CHECK(assignButton->isEnabled());
    CHECK_FALSE(clearButton->isEnabled());

    bool selectorFound = false;
    QTimer::singleShot(0, [&] {
        auto* selector = qobject_cast<QInputDialog*>(QApplication::activeModalWidget());
        if (selector == nullptr) {
            return;
        }
        auto* combo = selector->findChild<QComboBox*>();
        if (combo == nullptr) {
            return;
        }
        const int row = combo->findText(QStringLiteral("Custom Guard"), Qt::MatchContains);
        if (row < 0) {
            return;
        }
        combo->setCurrentIndex(row);
        selectorFound = true;
        selector->accept();
    });
    assignButton->click();
    CHECK(selectorFound);
    CHECK(dialog.changed());
    CHECK(tree->topLevelItem(0)->text(4) == QStringLiteral("Custom Guard"));
    CHECK(clearButton->isEnabled());

    ProReader protoReader;
    auto savedProto = protoReader.openFile(*protoPath);
    REQUIRE(savedProto != nullptr);
    CHECK(savedProto->critterData.aiPacket == static_cast<uint32_t>(expectedPacket));
    auto saved = project::FissionProtoProjectStore::load(project, &error);
    REQUIRE(saved.has_value());
    REQUIRE(saved->prototypes.size() == 1);
    CHECK_FALSE(saved->prototypes[0].legacyProperties.aiPacket.has_value());
    const auto generatedListPath = project.workspace().resolveContentPath("proto/critters/critters_object_test.lst");
    REQUIRE(generatedListPath.has_value());
    std::ifstream generatedList(*generatedListPath, std::ios::binary);
    REQUIRE(generatedList.is_open());
    const std::string generatedListText{ std::istreambuf_iterator<char>(generatedList), std::istreambuf_iterator<char>() };
    CHECK(generatedListText == "custom_guard\n");

    clearButton->click();
    CHECK_FALSE(clearButton->isEnabled());
    CHECK(tree->topLevelItem(0)->text(4) == QStringLiteral("Default (0)"));
    savedProto = protoReader.openFile(*protoPath);
    REQUIRE(savedProto != nullptr);
    CHECK(savedProto->critterData.aiPacket == 0U);
    saved = project::FissionProtoProjectStore::load(project, &error);
    REQUIRE(saved.has_value());
    REQUIRE(saved->prototypes.size() == 1);
    CHECK_FALSE(saved->prototypes[0].legacyProperties.aiPacket.has_value());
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
    tile->tileData.SID = 37;
    tile->tileData.flags = 0xA0000019u;
    tile->tileData.extendedFlags = 0xA1B2C3D4u;

    ProCommonFieldsWidget commonFields(resources);
    commonFields.loadFromPro(tile);
    auto* flatFlag = commonFields.findChild<QCheckBox*>(QStringLiteral("protoFlatFlagCheck"));
    auto* lightDistanceLabel = commonFields.findChild<QLabel*>(QStringLiteral("protoLightDistanceLabel"));
    auto* lightIntensityLabel = commonFields.findChild<QLabel*>(QStringLiteral("protoLightIntensityLabel"));
    REQUIRE(flatFlag != nullptr);
    REQUIRE(lightDistanceLabel != nullptr);
    REQUIRE(lightIntensityLabel != nullptr);
    CHECK_FALSE(flatFlag->isHidden());
    CHECK(lightDistanceLabel->isHidden());
    CHECK(lightIntensityLabel->isHidden());
    commonFields.saveToPro(tile);

    CHECK(tile->tileData.SID == 37);
    CHECK(tile->tileData.flags == 0xA0000019u);
    CHECK(tile->tileData.extendedFlags == 0xA1B2C3D4u);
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
    tile->tileData.SID = 37;
    tile->tileData.flags = 0xA0000019u;
    tile->tileData.extendedFlags = 0xA1B2C3D4u;

    ProTileWidget tileWidget(resources);
    tileWidget.setFissionProjectMode(true);
    tileWidget.loadFromPro(tile);

    auto* scriptId = tileWidget.findChild<QSpinBox*>(QStringLiteral("fissionTileScriptId"));
    REQUIRE(scriptId != nullptr);
    CHECK_FALSE(scriptId->isHidden());
    CHECK(scriptId->value() == 37);

    auto* extendedFlags = tileWidget.findChild<QLineEdit*>(QStringLiteral("fissionTileExtendedFlags"));
    REQUIRE(extendedFlags != nullptr);
    CHECK(extendedFlags->text() == QStringLiteral("A1B2C3D4"));
    extendedFlags->setText(QStringLiteral("FEDCBA98"));

    scriptId->setValue(-1);
    tileWidget.saveToPro(tile);
    CHECK(tile->tileData.SID == 0xFFFFFFFFu);
    CHECK(tile->tileData.flags == 0xA0000019u);
    CHECK(tile->tileData.extendedFlags == 0xFEDCBA98u);
}
