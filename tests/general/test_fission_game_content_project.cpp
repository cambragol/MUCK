#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <system_error>

#include "fission/FissionIds.h"
#include "fission/FissionArtRegistry.h"
#include "fission/FissionGvarRegistry.h"
#include "fission/FissionMessageRegistry.h"
#include "fission/FissionPipboyRegistry.h"
#include "fission/FissionVanillaGvarCatalog.h"
#include "project/FissionGameContentProject.h"
#include "reader/msg/MsgReader.h"
#include "resource/DataFileSystem.h"
#include "project/FissionGameContentProjectStore.h"
#include "project/Project.h"

namespace fs = std::filesystem;
using namespace geck::project;

namespace {

ProjectDescriptor makeDescriptor()
{
    ProjectDescriptor descriptor;
    descriptor.projectId = "123e4567-e89b-42d3-a456-426614174000";
    descriptor.displayName = "Game Content Test";
    descriptor.internalName = "game_content_test";
    descriptor.target = TargetProfileId::FissionFallout2;
    descriptor.dependencies = { "base_dependency" };
    return descriptor;
}

FissionGameContentProject makeContent()
{
    FissionGameContentProject content;
    content.gvars.push_back({ "QUEST_RESCUED_SLAVES", 0, "Quest progression" });
    content.gvars.push_back({ "QUEST_REACTOR_STATUS", -1, "Reactor state" });

    FissionQuestDefinition quest;
    quest.offset = 7;
    quest.areaName = "ModTown";
    quest.gvar.modName = "game_content_test";
    quest.gvar.symbol = "QUEST_RESCUED_SLAVES";
    quest.displayThreshold = 1;
    quest.completedThreshold = 3;
    quest.description = "Rescue the slaves from the raiders.";
    quest.audio = "QUEST_RESCUE";
    content.quests.push_back(std::move(quest));
    return content;
}

FissionGameContentResolveContext makeResolver()
{
    FissionGameContentResolveContext resolver;
    resolver.resolveGvarIndex = [](const FissionGvarReference& reference) -> std::optional<int> {
        if (reference.vanilla) {
            return reference.vanillaIndex;
        }
        if (reference.modName == "game_content_test") {
            return static_cast<int>(geck::fission::makeGvarIndex(reference.modName, reference.symbol));
        }
        if (reference.modName == "base_dependency" && reference.symbol == "BASE_QUEST_STATE") {
            return 4123;
        }
        return std::nullopt;
    };
    resolver.resolveAreaId = [](std::string_view name) -> std::optional<int> {
        if (name == "ModTown") {
            return 237;
        }
        return std::nullopt;
    };
    resolver.isPipboyBlockAvailable = [](std::string_view) { return true; };
    return resolver;
}

void writeFile(const fs::path& path, const std::string& contents)
{
    fs::create_directories(path.parent_path());
    std::ofstream output(path, std::ios::binary | std::ios::trunc);
    REQUIRE(output.is_open());
    output << contents;
    REQUIRE(output.good());
}

std::string readFile(const fs::path& path)
{
    std::ifstream input(path, std::ios::binary);
    REQUIRE(input.is_open());
    return { std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>() };
}

} // namespace

TEST_CASE("FISSION vanilla GVAR catalog uses source enum order only for known table sizes", "[fission][gvar][catalog]")
{
    REQUIRE(geck::fission::fissionVanillaGvarName(0, 696).has_value());
    CHECK(*geck::fission::fissionVanillaGvarName(0, 696) == "GVAR_PLAYER_REPUTATION");
    CHECK(*geck::fission::fissionVanillaGvarName(0, 618) == "F1_GVAR_CHILD_KILLER_SHADY");
    CHECK(*geck::fission::fissionVanillaGvarName(207, 618) == "F1_GVAR_Loxley_known");
    CHECK(*geck::fission::fissionVanillaGvarName(617, 618) == "F1_GVAR_ENEMY_BLADE");
    CHECK_FALSE(geck::fission::fissionVanillaGvarName(0, 617).has_value());
    CHECK_FALSE(geck::fission::fissionVanillaGvarName(0, 5).has_value());
    CHECK_FALSE(geck::fission::fissionVanillaGvarName(696, 696).has_value());
}

TEST_CASE("FISSION game content validates symbols, stable offsets and symbolic references", "[fission][game-content][validation]")
{
    const ProjectDescriptor descriptor = makeDescriptor();
    const auto content = makeContent();
    CHECK(validateFissionGameContentProject(descriptor, content).empty());

    auto invalid = content;
    invalid.gvars.push_back({ "quest_rescued_slaves", 10, {} });
    CHECK_FALSE(validateFissionGameContentProject(descriptor, invalid).empty());

    invalid = content;
    invalid.gvars[0].symbol = "1QUEST_STAGE";
    CHECK_FALSE(validateFissionGameContentProject(descriptor, invalid).empty());

    invalid = content;
    invalid.quests[0].offset = 100;
    CHECK_FALSE(validateFissionGameContentProject(descriptor, invalid).empty());

    invalid = content;
    invalid.quests[0].gvar.modName = "unlisted_mod";
    CHECK_FALSE(validateFissionGameContentProject(descriptor, invalid).empty());

    invalid = content;
    invalid.quests[0].areaName.clear();
    CHECK_FALSE(validateFissionGameContentProject(descriptor, invalid).empty());

    invalid = content;
    invalid.quests[0].description = "line one\nline two";
    CHECK_FALSE(validateFissionGameContentProject(descriptor, invalid).empty());
}

TEST_CASE("FISSION game content generates symbolic GVARs and resolved Quest runtime files", "[fission][game-content][serialize]")
{
    const ProjectDescriptor descriptor = makeDescriptor();
    const auto content = makeContent();
    std::string error;
    const auto files = serializeFissionGameContentProject(descriptor, content, makeResolver(), &error);
    REQUIRE(files.has_value());
    REQUIRE(files->files.size() == 4);

    CHECK(files->files[0].relativePath == "data/gvar_game_content_test.txt");
    CHECK(files->files[0].contents.find("QUEST_RESCUED_SLAVES := 0;") != std::string::npos);
    CHECK(files->files[0].contents.find("QUEST_REACTOR_STATUS := -1;") != std::string::npos);

    CHECK(files->files[1].relativePath == "data/quests_game_content_test.txt");
    const int expectedGvar = static_cast<int>(geck::fission::makeGvarIndex(
        "game_content_test", "QUEST_RESCUED_SLAVES"));
    CHECK(files->files[1].contents == "237, 7, " + std::to_string(expectedGvar) + ", 1, 3\n");

    CHECK(files->files[2].relativePath == "text/english/game/quests_game_content_test.msg");
    CHECK(files->files[2].contents == "{7}{QUEST_RESCUE}{Rescue the slaves from the raiders.}\n");
    CHECK(files->files[3].relativePath == "data/holodisk_game_content_test.txt");
    CHECK(files->files[3].contents.empty());
    geck::Msg parsedMessages = geck::parseMsg(files->files[2].relativePath, files->files[2].contents);
    REQUIRE(parsedMessages.getMessages().size() == 1);
    CHECK(parsedMessages.getMessages().at(7).audio == "QUEST_RESCUE");
    CHECK(parsedMessages.getMessages().at(7).text == "Rescue the slaves from the raiders.");

    // The emitted files must be accepted by the same registries MUCK uses to
    // inspect FISSION runtime data, not merely match expected text.
    const fs::path registryRoot = fs::path(GECK_TEST_TMP_DIR) / "fission_game_content_registry_roundtrip";
    std::error_code registryError;
    fs::remove_all(registryRoot, registryError);
    writeFile(registryRoot / "data/vault13.gam", "GAME_GLOBAL_VARS:\nBASE_GVAR=0;\n");
    writeFile(registryRoot / "data/quests.txt", "# Vanilla quest definitions\n");
    for (const FissionGameContentProjectFile& file : files->files) {
        writeFile(registryRoot / file.relativePath, file.contents);
    }

    geck::resource::DataFileSystem registryFiles;
    registryFiles.addDataPath(registryRoot);
    geck::fission::FissionGvarRegistry gvarRegistry;
    const auto gvarReport = gvarRegistry.rebuild(registryFiles);
    CHECK(gvarReport.vanillaCount == 1);
    CHECK(gvarReport.modEntriesScanned == 2);
    CHECK(gvarReport.entriesLoaded == 3);
    const auto* loadedGvar = gvarRegistry.findByName("game_content_test", "QUEST_RESCUED_SLAVES");
    REQUIRE(loadedGvar != nullptr);
    CHECK(loadedGvar->index == expectedGvar);
    CHECK(loadedGvar->defaultValue == 0);

    geck::fission::FissionMessageRegistry messageRegistry;
    const auto messageReport = messageRegistry.rebuild(registryFiles);
    CHECK(messageReport.messagesLoaded == 1);
    geck::fission::FissionPipboyRegistry pipboyRegistry;
    const auto pipboyReport = pipboyRegistry.rebuild(registryFiles, messageRegistry);
    CHECK(pipboyReport.modQuestEntriesLoaded == 1);
    const int expectedQuestSlot = static_cast<int>(geck::fission::makeQuestSlot("game_content_test", 7));
    const auto loadedQuest = pipboyRegistry.findQuest(expectedQuestSlot);
    REQUIRE(loadedQuest.has_value());
    CHECK(loadedQuest->location == 237);
    CHECK(loadedQuest->gvar == expectedGvar);
    CHECK(loadedQuest->displayThreshold == 1);
    CHECK(loadedQuest->completedThreshold == 3);
    const uint32_t expectedMessageId = geck::fission::makeMessageBlockBaseId(
        geck::fission::MessageBlockType::QUESTS, "game_content_test", "quests") + 7;
    CHECK(loadedQuest->descriptionMessageId == static_cast<int>(expectedMessageId));
    const auto loadedDescription = messageRegistry.find(
        geck::fission::FissionMessageList::QUESTS, static_cast<int>(expectedMessageId));
    REQUIRE(loadedDescription.has_value());
    CHECK(loadedDescription->audio == "QUEST_RESCUE");
    CHECK(loadedDescription->text == "Rescue the slaves from the raiders.");
    fs::remove_all(registryRoot, registryError);

    auto missingArea = makeResolver();
    missingArea.resolveAreaId = [](std::string_view) -> std::optional<int> { return std::nullopt; };
    CHECK_FALSE(serializeFissionGameContentProject(descriptor, content, missingArea, &error).has_value());
    CHECK(error.find("ModTown") != std::string::npos);

    // Every project GVAR must resolve, even when no Quest currently references
    // it, because FISSION will reject a colliding hash in the generated list.
    auto unusedGvarCollision = makeResolver();
    unusedGvarCollision.resolveGvarIndex = [](const FissionGvarReference& reference) -> std::optional<int> {
        if (reference.vanilla) {
            return reference.vanillaIndex;
        }
        if (reference.modName == "game_content_test" && reference.symbol == "QUEST_REACTOR_STATUS") {
            return std::nullopt;
        }
        if (reference.modName == "game_content_test") {
            return static_cast<int>(geck::fission::makeGvarIndex(reference.modName, reference.symbol));
        }
        if (reference.modName == "base_dependency" && reference.symbol == "BASE_QUEST_STATE") {
            return 4123;
        }
        return std::nullopt;
    };
    CHECK_FALSE(serializeFissionGameContentProject(descriptor, content, unusedGvarCollision, &error).has_value());
    CHECK(error.find("QUEST_REACTOR_STATUS") != std::string::npos);

    auto fieldBoundaries = content;
    fieldBoundaries.quests[0].description.assign(1023, 'D');
    fieldBoundaries.quests[0].audio.assign(1023, 'A');
    CHECK(serializeFissionGameContentProject(descriptor, fieldBoundaries, makeResolver(), &error).has_value());
    fieldBoundaries.quests[0].description.push_back('D');
    CHECK_FALSE(serializeFissionGameContentProject(descriptor, fieldBoundaries, makeResolver(), &error).has_value());
    fieldBoundaries.quests[0].description.assign(1023, 'D');
    fieldBoundaries.quests[0].audio.push_back('A');
    CHECK_FALSE(serializeFissionGameContentProject(descriptor, fieldBoundaries, makeResolver(), &error).has_value());
}

TEST_CASE("FISSION holodisk authoring generates and reloads native Pip-Boy blocks", "[fission][game-content][holodisk]")
{
    const ProjectDescriptor descriptor = makeDescriptor();
    auto content = makeContent();
    FissionHolodiskDefinition holodisk;
    holodisk.blockKey = "archive_01";
    holodisk.gvar.modName = "game_content_test";
    holodisk.gvar.symbol = "QUEST_RESCUED_SLAVES";
    holodisk.title = "Vault Log 01";
    holodisk.audio = "VAULT_LOG_01";
    holodisk.body = "First line\nSecond line\n\nNew paragraph";
    content.holodisks.push_back(holodisk);

    std::string error;
    const auto files = serializeFissionGameContentProject(descriptor, content, makeResolver(), &error);
    REQUIRE(files.has_value());
    REQUIRE(files->files.size() == 5);
    CHECK(files->files[3].relativePath == "data/holodisk_game_content_test.txt");
    const int expectedGvar = static_cast<int>(geck::fission::makeGvarIndex(
        "game_content_test", "QUEST_RESCUED_SLAVES"));
    CHECK(files->files[3].contents == std::to_string(expectedGvar) + ", archive_01\n");
    CHECK(files->files[4].relativePath
        == "text/english/game/holodisk_game_content_test_archive_01.msg");

    const geck::Msg parsed = geck::parseMsg(files->files[4].relativePath, files->files[4].contents);
    REQUIRE(parsed.getMessages().size() == 6);
    CHECK(parsed.getMessages().at(0).audio == "VAULT_LOG_01");
    CHECK(parsed.getMessages().at(0).text == "Vault Log 01");
    CHECK(parsed.getMessages().at(1).text == "First line");
    CHECK(parsed.getMessages().at(2).text == "Second line");
    CHECK(parsed.getMessages().at(3).text == "**END-PAR**");
    CHECK(parsed.getMessages().at(4).text == "New paragraph");
    CHECK(parsed.getMessages().at(5).text == "**END-DISK**");

    const fs::path registryRoot = fs::path(GECK_TEST_TMP_DIR) / "fission_holodisk_registry_roundtrip";
    std::error_code registryError;
    fs::remove_all(registryRoot, registryError);
    writeFile(registryRoot / "data/vault13.gam", "GAME_GLOBAL_VARS:\nBASE_GVAR=0;\n");
    writeFile(registryRoot / "data/quests.txt", "# Vanilla quest definitions\n");
    for (const FissionGameContentProjectFile& file : files->files) {
        writeFile(registryRoot / file.relativePath, file.contents);
    }

    geck::resource::DataFileSystem registryFiles;
    registryFiles.addDataPath(registryRoot);
    geck::fission::FissionGvarRegistry gvarRegistry;
    const auto gvarReport = gvarRegistry.rebuild(registryFiles);
    CHECK(gvarReport.entriesLoaded == 3);
    geck::fission::FissionMessageRegistry messageRegistry;
    const auto messageReport = messageRegistry.rebuild(registryFiles);
    CHECK(messageReport.messageFilesLoaded == 2);
    CHECK(messageReport.messagesLoaded == 7);
    geck::fission::FissionPipboyRegistry pipboyRegistry;
    const auto pipboyReport = pipboyRegistry.rebuild(registryFiles, messageRegistry);
    CHECK(pipboyReport.modHolodisksLoaded == 1);
    CHECK(pipboyReport.missingHolodiskMessageFiles == 0);
    CHECK(pipboyReport.invalidHolodiskMessageFiles == 0);
    const auto holodisks = pipboyRegistry.holodisks();
    REQUIRE(holodisks.size() == 1);
    CHECK(holodisks[0].gvar == expectedGvar);
    CHECK(holodisks[0].modName == "game_content_test");
    CHECK(holodisks[0].blockKey == "archive_01");
    const uint32_t baseId = geck::fission::makeMessageBlockBaseId(
        geck::fission::MessageBlockType::PIPBOY, "game_content_test", "archive_01");
    CHECK(holodisks[0].nameMessageId == static_cast<int>(baseId));
    CHECK(holodisks[0].descriptionMessageId == static_cast<int>(baseId + 1U));
    const auto loadedTitle = messageRegistry.find(
        geck::fission::FissionMessageList::PIPBOY, static_cast<int>(baseId));
    REQUIRE(loadedTitle.has_value());
    CHECK(loadedTitle->audio == "VAULT_LOG_01");
    CHECK(loadedTitle->text == "Vault Log 01");
    const auto paragraphMarker = messageRegistry.find(
        geck::fission::FissionMessageList::PIPBOY, static_cast<int>(baseId + 3U));
    const auto endMarker = messageRegistry.find(
        geck::fission::FissionMessageList::PIPBOY, static_cast<int>(baseId + 5U));
    REQUIRE(paragraphMarker.has_value());
    REQUIRE(endMarker.has_value());
    CHECK(paragraphMarker->text == "**END-PAR**");
    CHECK(endMarker->text == "**END-DISK**");
    fs::remove_all(registryRoot, registryError);

    auto occupiedBlock = makeResolver();
    occupiedBlock.isPipboyBlockAvailable = [](std::string_view) { return false; };
    CHECK_FALSE(serializeFissionGameContentProject(descriptor, content, occupiedBlock, &error).has_value());
    CHECK(error.find("collides") != std::string::npos);

    auto invalid = content;
    invalid.holodisks[0].gvar.symbol = "MISSING_GVAR";
    CHECK_FALSE(validateFissionGameContentProject(descriptor, invalid).empty());
    invalid = content;
    invalid.holodisks[0].body = "Text\n**END-DISK**";
    CHECK_FALSE(validateFissionGameContentProject(descriptor, invalid).empty());
    invalid = content;
    invalid.holodisks.push_back(holodisk);
    invalid.holodisks.back().blockKey = "archive_02";
    CHECK_FALSE(validateFissionGameContentProject(descriptor, invalid).empty());

    invalid = content;
    invalid.holodisks[0].audio = "sound/pipboy/invalid_path";
    CHECK_FALSE(validateFissionGameContentProject(descriptor, invalid).empty());

    invalid = content;
    invalid.holodisks[0].body.clear();
    for (int line = 0; line < 198; ++line) {
        if (!invalid.holodisks[0].body.empty()) {
            invalid.holodisks[0].body += '\n';
        }
        invalid.holodisks[0].body += "line";
    }
    CHECK(validateFissionGameContentProject(descriptor, invalid).empty());
    invalid.holodisks[0].body += "\nextra";
    CHECK_FALSE(validateFissionGameContentProject(descriptor, invalid).empty());
}

TEST_CASE("FISSION game content store atomically saves and reloads authoring metadata", "[fission][game-content][store]")
{
    const fs::path root = fs::path(GECK_TEST_TMP_DIR) / "fission_game_content_store";
    std::error_code ec;
    fs::remove_all(root, ec);

    Project project = Project::create(makeDescriptor(), root);
    std::string error;
    REQUIRE(project.createWorkspace(&error));

    const FissionGameContentProject source = makeContent();
    REQUIRE(FissionGameContentProjectStore::save(project, source, makeResolver(), &error));

    const auto gvarPath = project.workspace().resolveContentPath("data/gvar_game_content_test.txt");
    const auto questPath = project.workspace().resolveContentPath("data/quests_game_content_test.txt");
    const auto messagesPath = project.workspace().resolveContentPath("text/english/game/quests_game_content_test.msg");
    REQUIRE(gvarPath.has_value());
    REQUIRE(questPath.has_value());
    REQUIRE(messagesPath.has_value());
    CHECK(fs::is_regular_file(*gvarPath));
    CHECK(fs::is_regular_file(*questPath));
    CHECK(fs::is_regular_file(*messagesPath));
    const auto holodiskListPath = project.workspace().resolveContentPath("data/holodisk_game_content_test.txt");
    REQUIRE(holodiskListPath.has_value());
    CHECK(fs::is_regular_file(*holodiskListPath));
    CHECK(readFile(*holodiskListPath).empty());

    const auto loaded = FissionGameContentProjectStore::load(project, &error);
    REQUIRE(loaded.has_value());
    REQUIRE(loaded->gvars.size() == 2);
    REQUIRE(loaded->quests.size() == 1);
    CHECK(loaded->gvars[1].initialValue == -1);
    CHECK(loaded->quests[0].offset == 7);
    CHECK(loaded->quests[0].gvar.symbol == "QUEST_RESCUED_SLAVES");
    CHECK(loaded->quests[0].description == "Rescue the slaves from the raiders.");

    auto updated = *loaded;
    updated.gvars[0].initialValue = 4;
    REQUIRE(FissionGameContentProjectStore::save(project, updated, makeResolver(), &error));
    CHECK(readFile(*gvarPath).find("QUEST_RESCUED_SLAVES := 4;") != std::string::npos);

    // Missing generated files are restored from the project model, while
    // externally modified files are still protected by the snapshot check.
    fs::remove(*messagesPath, ec);
    REQUIRE(FissionGameContentProjectStore::save(project, updated, makeResolver(), &error));
    CHECK(fs::is_regular_file(*messagesPath));
    CHECK(readFile(*messagesPath).find("Rescue the slaves") != std::string::npos);

    // Removing a Quest must not require resolving its previous area or GVAR.
    // The store compares the previously generated file snapshots instead of
    // regenerating old output from references that may no longer be available.
    auto withoutQuest = updated;
    withoutQuest.quests.clear();
    auto unavailableOldArea = makeResolver();
    unavailableOldArea.resolveAreaId = [](std::string_view) -> std::optional<int> { return std::nullopt; };
    REQUIRE(FissionGameContentProjectStore::save(project, withoutQuest, unavailableOldArea, &error));
    CHECK(readFile(*questPath).empty());
    CHECK(readFile(*messagesPath).empty());

    // Holodisk message outputs are tracked individually and removed when the
    // author removes the holodisk from the project model.
    auto withHolodisk = updated;
    FissionHolodiskDefinition holodisk;
    holodisk.blockKey = "terminal_log";
    holodisk.gvar.modName = "game_content_test";
    holodisk.gvar.symbol = "QUEST_RESCUED_SLAVES";
    holodisk.title = "Terminal Log";
    holodisk.body = "First line\nSecond line";
    withHolodisk.holodisks.push_back(holodisk);
    REQUIRE(FissionGameContentProjectStore::save(project, withHolodisk, makeResolver(), &error));
    const auto holodiskMessagesPath = project.workspace().resolveContentPath(
        "text/english/game/holodisk_game_content_test_terminal_log.msg");
    REQUIRE(holodiskMessagesPath.has_value());
    CHECK(fs::is_regular_file(*holodiskMessagesPath));
    const auto loadedWithHolodisk = FissionGameContentProjectStore::load(project, &error);
    REQUIRE(loadedWithHolodisk.has_value());
    REQUIRE(loadedWithHolodisk->holodisks.size() == 1);
    CHECK(loadedWithHolodisk->holodisks[0].blockKey == "terminal_log");

    withHolodisk.holodisks.clear();
    REQUIRE(FissionGameContentProjectStore::save(project, withHolodisk, makeResolver(), &error));
    CHECK_FALSE(fs::exists(*holodiskMessagesPath));

    fs::remove_all(root, ec);
}

TEST_CASE("FISSION game content store protects unimported and externally modified runtime files", "[fission][game-content][store][safety]")
{
    const fs::path root = fs::path(GECK_TEST_TMP_DIR) / "fission_game_content_protection";
    std::error_code ec;
    fs::remove_all(root, ec);

    Project project = Project::create(makeDescriptor(), root);
    std::string error;
    REQUIRE(project.createWorkspace(&error));
    const auto preexisting = project.workspace().resolveContentPath("data/gvar_game_content_test.txt");
    REQUIRE(preexisting.has_value());
    writeFile(*preexisting, "HAND_AUTHORED := 7;\n");
    CHECK_FALSE(FissionGameContentProjectStore::load(project, &error).has_value());
    CHECK(error.find("without MUCK game-content metadata") != std::string::npos);

    fs::remove(*preexisting, ec);
    REQUIRE(FissionGameContentProjectStore::save(project, makeContent(), makeResolver(), &error));
    writeFile(*preexisting, "CHANGED_OUTSIDE_MUCK := 99;\n");
    auto updated = makeContent();
    updated.gvars[0].initialValue = 22;
    CHECK_FALSE(FissionGameContentProjectStore::save(project, updated, makeResolver(), &error));
    CHECK(error.find("changed outside MUCK") != std::string::npos);
    CHECK(readFile(*preexisting) == "CHANGED_OUTSIDE_MUCK := 99;\n");

    fs::remove_all(root, ec);
}


TEST_CASE("FISSION game content generates native head and background registrations", "[fission][game-content][npc-presentation]")
{
    const ProjectDescriptor descriptor = makeDescriptor();
    auto content = makeContent();
    FissionHeadDefinition head;
    head.assetName = "vault_head";
    head.goodFidgetCount = 3;
    head.neutralFidgetCount = 2;
    head.badFidgetCount = 1;
    head.npcScript = "guardtalk";
    head.backgroundGvar = content.quests.front().gvar;
    head.staticBackground = "vault_bg";
    content.heads.push_back(head);
    content.backgrounds.push_back({ "vault_bg" });

    auto resolver = makeResolver();
    resolver.isScriptAvailable = [](std::string_view name) { return name == "guardtalk"; };
    resolver.resolveBackgroundIndex = [](std::string_view name) -> std::optional<int> {
        if (name == "vault_bg") return static_cast<int>(geck::fission::makeArtIndex(name));
        return std::nullopt;
    };
    resolver.isHeadAssetAvailable = [](std::string_view name) { return name == "vault_head"; };
    resolver.isBackgroundAssetAvailable = [](std::string_view name) { return name == "vault_bg"; };

    std::string error;
    const auto files = serializeFissionGameContentProject(descriptor, content, resolver, &error);
    REQUIRE(files.has_value());
    REQUIRE(files->files.size() == 6);

    const auto headList = std::find_if(files->files.begin(), files->files.end(), [](const auto& file) {
        return file.relativePath == "art/heads/heads_game_content_test.lst";
    });
    REQUIRE(headList != files->files.end());
    const int gvarIndex = static_cast<int>(geck::fission::makeGvarIndex(
        "game_content_test", "QUEST_RESCUED_SLAVES"));
    const int backgroundIndex = static_cast<int>(geck::fission::makeArtIndex("vault_bg"));
    CHECK(headList->contents == "vault_head,3,2,1 npc_script=guardtalk bg_gvar="
        + std::to_string(gvarIndex) + " background=" + std::to_string(backgroundIndex) + "\n");

    const auto backgroundList = std::find_if(files->files.begin(), files->files.end(), [](const auto& file) {
        return file.relativePath == "art/backgrnd/backgrnd_game_content_test.lst";
    });
    REQUIRE(backgroundList != files->files.end());
    CHECK(backgroundList->contents == "vault_bg\n");

    const fs::path registryRoot = fs::path(GECK_TEST_TMP_DIR) / "fission_npc_presentation_registry_roundtrip";
    std::error_code ec;
    fs::remove_all(registryRoot, ec);
    writeFile(registryRoot / "art/heads/vault_head.frm", "head resource");
    writeFile(registryRoot / "art/backgrnd/vault_bg.frm", "background resource");
    for (const auto& file : files->files) writeFile(registryRoot / file.relativePath, file.contents);
    geck::resource::DataFileSystem registryFiles;
    registryFiles.addDataPath(registryRoot);
    geck::fission::FissionArtRegistry artRegistry;
    const auto artReport = artRegistry.rebuild(registryFiles);
    CHECK(artReport.collisions.empty());
    const auto loadedHead = artRegistry.findByIndex(geck::fission::ArtType::HEAD,
        static_cast<int>(geck::fission::makeArtIndex("vault_head")));
    REQUIRE(loadedHead.has_value());
    CHECK(loadedHead->npcScript == "guardtalk");
    REQUIRE(loadedHead->backgroundGvarIndex.has_value());
    CHECK(*loadedHead->backgroundGvarIndex == gvarIndex);
    REQUIRE(loadedHead->staticBackgroundIndex.has_value());
    CHECK(*loadedHead->staticBackgroundIndex == backgroundIndex);
    const auto loadedBackground = artRegistry.findByIndex(geck::fission::ArtType::BACKGROUND, backgroundIndex);
    REQUIRE(loadedBackground.has_value());
    CHECK(loadedBackground->assetBaseName == "vault_bg");
    fs::remove_all(registryRoot, ec);

    auto missingScript = resolver;
    missingScript.isScriptAvailable = [](std::string_view) { return false; };
    CHECK_FALSE(serializeFissionGameContentProject(descriptor, content, missingScript, &error).has_value());
    CHECK(error.find("guardtalk") != std::string::npos);

    auto excessiveFidgets = content;
    excessiveFidgets.heads.front().goodFidgetCount = 4;
    const auto fidgetIssues = validateFissionGameContentProject(descriptor, excessiveFidgets);
    CHECK(std::any_of(fidgetIssues.begin(), fidgetIssues.end(), [](const auto& issue) {
        return issue.field == "heads[0].fidgets" && issue.message.find("at most three") != std::string::npos;
    }));
    CHECK_FALSE(serializeFissionGameContentProject(descriptor, excessiveFidgets, resolver, &error).has_value());
    CHECK(error.find("at most three") != std::string::npos);
}

TEST_CASE("FISSION game content store persists NPC head and background metadata", "[fission][game-content][store][npc-presentation]")
{
    const fs::path root = fs::path(GECK_TEST_TMP_DIR) / "fission_game_content_npc_store";
    std::error_code ec;
    fs::remove_all(root, ec);
    Project project = Project::create(makeDescriptor(), root);
    std::string error;
    REQUIRE(project.createWorkspace(&error));

    auto content = makeContent();
    content.heads.push_back({ "vault_head", 3, 2, 1, "guardtalk", content.quests.front().gvar, "vault_bg" });
    content.backgrounds.push_back({ "vault_bg" });
    const auto headPath = project.workspace().resolveContentPath("art/heads/vault_head.frm");
    const auto backgroundPath = project.workspace().resolveContentPath("art/backgrnd/vault_bg.frm");
    REQUIRE(headPath.has_value());
    REQUIRE(backgroundPath.has_value());
    writeFile(*headPath, "head resource");
    writeFile(*backgroundPath, "background resource");

    auto resolver = makeResolver();
    resolver.isScriptAvailable = [](std::string_view name) { return name == "guardtalk"; };
    resolver.resolveBackgroundIndex = [](std::string_view name) -> std::optional<int> {
        return name == "vault_bg" ? std::optional<int>(static_cast<int>(geck::fission::makeArtIndex(name))) : std::nullopt;
    };
    resolver.isHeadAssetAvailable = [](std::string_view name) { return name == "vault_head"; };
    resolver.isBackgroundAssetAvailable = [](std::string_view name) { return name == "vault_bg"; };

    REQUIRE(FissionGameContentProjectStore::save(project, content, resolver, &error));
    const auto headListPath = project.workspace().resolveContentPath("art/heads/heads_game_content_test.lst");
    const auto backgroundListPath = project.workspace().resolveContentPath("art/backgrnd/backgrnd_game_content_test.lst");
    REQUIRE(headListPath.has_value());
    REQUIRE(backgroundListPath.has_value());
    CHECK(readFile(*headListPath).find("npc_script=guardtalk") != std::string::npos);
    CHECK(readFile(*backgroundListPath) == "vault_bg\n");

    const auto loaded = FissionGameContentProjectStore::load(project, &error);
    REQUIRE(loaded.has_value());
    REQUIRE(loaded->heads.size() == 1);
    REQUIRE(loaded->backgrounds.size() == 1);
    CHECK(loaded->heads[0].assetName == "vault_head");
    CHECK(loaded->heads[0].npcScript == "guardtalk");
    REQUIRE(loaded->heads[0].backgroundGvar.has_value());
    CHECK(loaded->heads[0].backgroundGvar->symbol == "QUEST_RESCUED_SLAVES");
    CHECK(loaded->heads[0].staticBackground == "vault_bg");
    CHECK(loaded->backgrounds[0].assetName == "vault_bg");

    auto withoutHeads = *loaded;
    withoutHeads.heads.clear();
    withoutHeads.backgrounds.clear();
    REQUIRE(FissionGameContentProjectStore::save(project, withoutHeads, resolver, &error));
    CHECK_FALSE(fs::exists(*headListPath));
    CHECK_FALSE(fs::exists(*backgroundListPath));
    CHECK(fs::is_regular_file(*headPath));
    CHECK(fs::is_regular_file(*backgroundPath));
    fs::remove_all(root, ec);
}
