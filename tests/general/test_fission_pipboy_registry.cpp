#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>

#include "fission/FissionIds.h"
#include "fission/FissionMessageRegistry.h"
#include "fission/FissionPipboyRegistry.h"
#include "resource/DataFileSystem.h"
#include "resource/GameResources.h"

namespace fs = std::filesystem;
using geck::fission::FissionMessageList;
using geck::fission::FissionMessageRegistry;
using geck::fission::FissionPipboyRegistry;
using geck::fission::MessageBlockType;
using geck::fission::makeMessageBlockBaseId;
using geck::fission::makeQuestSlot;
using geck::resource::DataFileSystem;
using geck::resource::GameResources;

namespace {

void writeFile(const fs::path& path, const std::string& contents)
{
    fs::create_directories(path.parent_path());
    std::ofstream stream(path, std::ios::binary);
    REQUIRE(stream.is_open());
    stream << contents;
    REQUIRE(stream.good());
}

fs::path testRoot(const char* name)
{
    return fs::path(GECK_TEST_TMP_DIR) / name;
}

void addBaseQuestFile(const fs::path& root)
{
    writeFile(root / "data/quests.txt",
        "# Vanilla quests\r\n"
        "100, 10, 5, 1, 2\r\n"
        "200, 20, 6, 0, 1\r\n");
}

} // namespace

TEST_CASE("FISSION Pip-Boy registry preserves vanilla quest slots and holodisk order", "[fission][pipboy][registry][vanilla]")
{
    const fs::path root = testRoot("fission_pipboy_vanilla");
    std::error_code ec;
    fs::remove_all(root, ec);

    addBaseQuestFile(root);
    writeFile(root / "data/holodisk.txt",
        "# GVAR, name ID, description ID\r\n"
        "10, 100, 101\r\n"
        "20 200 201\r\n");

    DataFileSystem files;
    files.addDataPath(root);
    FissionMessageRegistry messages;
    const auto messageReport = messages.rebuild(files);
    CHECK(messageReport.messageFilesLoaded == 0);

    FissionPipboyRegistry registry;
    const auto report = registry.rebuild(files, messages);

    CHECK(report.vanillaQuestFileFound);
    CHECK(report.vanillaQuestsLoaded == 2);
    CHECK(report.vanillaHolodiskFileFound);
    CHECK(report.vanillaHolodisksLoaded == 2);

    const auto quests = registry.quests();
    REQUIRE(quests.size() == 2);
    CHECK(quests[0].slot == 0);
    CHECK(quests[0].location == 100);
    CHECK(quests[0].descriptionMessageId == 10);
    CHECK(quests[0].gvar == 5);
    CHECK(quests[0].vanilla);
    CHECK(quests[1].slot == 1);
    CHECK(quests[1].completedThreshold == 1);

    const auto holodisks = registry.holodisks();
    REQUIRE(holodisks.size() == 2);
    CHECK(holodisks[0].gvar == 10);
    CHECK(holodisks[0].nameMessageId == 100);
    CHECK(holodisks[0].descriptionMessageId == 101);
    CHECK(holodisks[1].gvar == 20);
    CHECK(holodisks[1].vanilla);

    fs::remove_all(root, ec);
}

TEST_CASE("FISSION mod quests use hashed slots and block-relative message IDs", "[fission][pipboy][registry][quests]")
{
    const fs::path root = testRoot("fission_pipboy_mod_quests");
    std::error_code ec;
    fs::remove_all(root, ec);

    addBaseQuestFile(root);
    writeFile(root / "data/quests_QuestMod.txt",
        "# location, message offset, GVAR, display threshold, completed threshold\n"
        "1500, 5, 77, 2, 4\n"
        "1501, 9, 78, 3, 5\n"
        "1502, 13, 79, 4, 6\n");
    writeFile(root / "text/english/game/quests_QuestMod.msg",
        "{5}{}{First mod quest}\n"
        "{9}{}{Second mod quest}\n");

    DataFileSystem files;
    files.addDataPath(root);
    FissionMessageRegistry messages;
    const auto messageReport = messages.rebuild(files);
    CHECK(messageReport.messagesLoaded == 2);

    FissionPipboyRegistry registry;
    const auto report = registry.rebuild(files, messages);

    CHECK(report.modQuestFilesScanned == 1);
    CHECK(report.modQuestEntriesScanned == 3);
    CHECK(report.modQuestEntriesLoaded == 3);
    CHECK(report.questCollisions == 0);

    const int firstSlot = makeQuestSlot("QuestMod", 5);
    const auto first = registry.findQuest(firstSlot);
    REQUIRE(first.has_value());
    CHECK(first->location == 1500);
    CHECK(first->gvar == 77);
    CHECK(first->displayThreshold == 2);
    CHECK(first->completedThreshold == 4);
    CHECK(first->descriptionMessageId == static_cast<int>(
        makeMessageBlockBaseId(MessageBlockType::QUESTS, "QuestMod", "quests") + 5));
    CHECK_FALSE(first->vanilla);
    CHECK(first->modName == "QuestMod");

    const int secondSlot = makeQuestSlot("QuestMod", 9);
    const auto second = registry.findQuest(secondSlot);
    REQUIRE(second.has_value());
    CHECK(second->descriptionMessageId == static_cast<int>(
        makeMessageBlockBaseId(MessageBlockType::QUESTS, "QuestMod", "quests") + 9));
    const auto message = messages.find(FissionMessageList::QUESTS, second->descriptionMessageId);
    REQUIRE(message.has_value());
    CHECK(message->text == "Second mod quest");

    const int thirdSlot = makeQuestSlot("QuestMod", 13);
    const auto third = registry.findQuest(thirdSlot);
    REQUIRE(third.has_value());
    CHECK(third->location == 1502);
    CHECK(third->descriptionMessageId == static_cast<int>(
        makeMessageBlockBaseId(MessageBlockType::QUESTS, "QuestMod", "quests") + 13));
    CHECK_FALSE(messages.find(FissionMessageList::QUESTS, third->descriptionMessageId).has_value());

    fs::remove_all(root, ec);
}

TEST_CASE("FISSION mod quest slot collisions keep the first filename-ordered entry within one mount", "[fission][pipboy][registry][collision]")
{
    const fs::path root = testRoot("fission_pipboy_quest_collision");
    std::error_code ec;
    fs::remove_all(root, ec);

    addBaseQuestFile(root);
    writeFile(root / "data/quests_Mod6.txt", "1600, 1, 6, 1, 1\n");
    writeFile(root / "data/quests_Mod150.txt", "1500, 1, 5, 1, 1\n");

    const int slotA = makeQuestSlot("Mod6", 1);
    const int slotB = makeQuestSlot("Mod150", 1);
    REQUIRE(slotA == slotB);

    DataFileSystem files;
    files.addDataPath(root);
    FissionMessageRegistry messages;
    (void)messages.rebuild(files);

    FissionPipboyRegistry registry;
    const auto report = registry.rebuild(files, messages);

    REQUIRE(report.collisions.size() == 1);
    CHECK(report.collisions.front().slot == slotA);
    CHECK(report.collisions.front().existingModName == "Mod150");
    CHECK(report.collisions.front().rejectedModName == "Mod6");
    const auto winner = registry.findQuest(slotA);
    REQUIRE(winner.has_value());
    CHECK(winner->modName == "Mod150");
    CHECK(winner->location == 1500);

    fs::remove_all(root, ec);
}

TEST_CASE("FISSION mod quest entries with location zero may be replaced", "[fission][pipboy][registry][collision]")
{
    const fs::path root = testRoot("fission_pipboy_quest_zero_location");
    std::error_code ec;
    fs::remove_all(root, ec);

    addBaseQuestFile(root);
    writeFile(root / "data/quests_Mod6.txt", "1600, 1, 6, 1, 1\n");
    writeFile(root / "data/quests_Mod150.txt", "0, 1, 5, 1, 1\n");

    const int slot = makeQuestSlot("Mod6", 1);
    REQUIRE(slot == makeQuestSlot("Mod150", 1));

    DataFileSystem files;
    files.addDataPath(root);
    FissionMessageRegistry messages;
    (void)messages.rebuild(files);

    FissionPipboyRegistry registry;
    const auto report = registry.rebuild(files, messages);

    CHECK(report.questCollisions == 0);
    CHECK(report.modQuestEntriesLoaded == 2);
    const auto winner = registry.findQuest(slot);
    REQUIRE(winner.has_value());
    CHECK(winner->modName == "Mod6");
    CHECK(winner->location == 1600);

    fs::remove_all(root, ec);
}

TEST_CASE("FISSION mod holodisks follow filename order within one mount and require a loaded message file", "[fission][pipboy][registry][holodisks]")
{
    const fs::path root = testRoot("fission_pipboy_mod_holodisks");
    std::error_code ec;
    fs::remove_all(root, ec);

    addBaseQuestFile(root);
    writeFile(root / "data/holodisk_Zeta.txt", "30, FieldNotes\n");
    writeFile(root / "data/holodisk_Alpha.txt",
        "10, Intro\n"
        "11, MissingBlock\n");
    writeFile(root / "text/english/game/holodisk_Alpha_Intro.msg",
        "{0}{}{Alpha title}\n{1}{}{Alpha text}\n");
    writeFile(root / "text/english/game/holodisk_Zeta_FieldNotes.msg",
        "{0}{}{Field notes}\n{1}{}{Notes text}\n");

    DataFileSystem files;
    files.addDataPath(root);
    FissionMessageRegistry messages;
    const auto messageReport = messages.rebuild(files);

    CHECK(messageReport.messagesLoaded == 4);
    CHECK(messageReport.missingMessageFiles == 1);

    FissionPipboyRegistry registry;
    const auto report = registry.rebuild(files, messages);

    CHECK(report.modHolodiskFilesScanned == 2);
    CHECK(report.modHolodiskEntriesScanned == 3);
    CHECK(report.modHolodisksLoaded == 2);
    CHECK(report.missingHolodiskMessageFiles == 1);

    const auto holodisks = registry.holodisks();
    REQUIRE(holodisks.size() == 2);
    CHECK(holodisks[0].modName == "Alpha");
    CHECK(holodisks[0].blockKey == "Intro");
    CHECK(holodisks[0].nameMessageId == static_cast<int>(
        makeMessageBlockBaseId(MessageBlockType::PIPBOY, "Alpha", "Intro")));
    CHECK(holodisks[0].descriptionMessageId == holodisks[0].nameMessageId + 1);
    CHECK(holodisks[1].modName == "Zeta");

    fs::remove_all(root, ec);
}

TEST_CASE("FISSION Pip-Boy registry follows localized message fallback and rejects malformed blocks", "[fission][pipboy][registry][localization]")
{
    const fs::path root = testRoot("fission_pipboy_localized");
    std::error_code ec;
    fs::remove_all(root, ec);

    addBaseQuestFile(root);
    writeFile(root / "data/holodisk_Localized.txt", "40, EnglishBlock\n41, BrokenBlock\n");
    writeFile(root / "text/english/game/holodisk_Localized_EnglishBlock.msg",
        "{0}{}{English title}\n{1}{}{English text}\n");
    writeFile(root / "text/french/game/holodisk_Localized_BrokenBlock.msg",
        "{0}{audio only}\n");

    DataFileSystem files;
    files.addDataPath(root);
    FissionMessageRegistry messages;
    const auto messageReport = messages.rebuild(files, "french");
    CHECK(messageReport.malformedMessageLines == 1);

    FissionPipboyRegistry registry;
    const auto report = registry.rebuild(files, messages, "french");

    CHECK(report.modHolodisksLoaded == 1);
    CHECK(report.invalidHolodiskMessageFiles == 1);
    const auto holodisks = registry.holodisks();
    REQUIRE(holodisks.size() == 1);
    CHECK(holodisks.front().blockKey == "EnglishBlock");
    CHECK(holodisks.front().messagePath == fs::path("text/english/game/holodisk_Localized_EnglishBlock.msg"));

    fs::remove_all(root, ec);
}

TEST_CASE("FISSION Pip-Boy registry is available through GameResources and rebuilds after cache clearing", "[fission][pipboy][registry][resources]")
{
    const fs::path root = testRoot("fission_pipboy_game_resources");
    std::error_code ec;
    fs::remove_all(root, ec);

    addBaseQuestFile(root);
    writeFile(root / "data/holodisk_ResourceMod.txt", "50, Datapad\n");
    writeFile(root / "text/english/game/holodisk_ResourceMod_Datapad.msg",
        "{0}{}{Datapad}\n{1}{}{Data}\n");

    GameResources resources;
    resources.files().addDataPath(root);

    const auto quest = resources.fissionQuest(0);
    REQUIRE(quest.has_value());
    CHECK(quest->location == 100);
    auto holodisks = resources.fissionHolodisks();
    REQUIRE(holodisks.size() == 1);
    CHECK(holodisks.front().blockKey == "Datapad");

    writeFile(root / "data/quests.txt", "300, 30, 9, 1, 2\n");
    resources.files().refresh();
    resources.clearCaches();

    const auto rebuiltQuest = resources.fissionQuest(0);
    REQUIRE(rebuiltQuest.has_value());
    CHECK(rebuiltQuest->location == 300);

    fs::remove_all(root, ec);
}

TEST_CASE("FISSION Pip-Boy registry reports a missing mandatory vanilla quest file", "[fission][pipboy][registry][errors]")
{
    const fs::path root = testRoot("fission_pipboy_missing_quests");
    std::error_code ec;
    fs::remove_all(root, ec);

    DataFileSystem files;
    files.addDataPath(root);
    FissionMessageRegistry messages;
    (void)messages.rebuild(files);

    FissionPipboyRegistry registry;
    const auto report = registry.rebuild(files, messages);
    CHECK_FALSE(report.vanillaQuestFileFound);
    CHECK_FALSE(report.error.empty());
    CHECK(registry.quests().empty());
    CHECK(registry.holodisks().empty());

    fs::remove_all(root, ec);
}

TEST_CASE("FISSION quest collisions and holodisks follow mounted-source order", "[fission][pipboy][registry][mount-order]")
{
    const fs::path root = testRoot("fission_pipboy_mount_order");
    const fs::path base = root / "base";
    const fs::path lowerPriority = root / "lower";
    const fs::path higherPriority = root / "higher";
    std::error_code ec;
    fs::remove_all(root, ec);

    addBaseQuestFile(base);
    // Mod6 and Mod150 intentionally collide in the quest-slot hash. Mod150's
    // filename sorts first, so these fixtures distinguish filename order from mount order.
    writeFile(lowerPriority / "master.dat", ""); // Mount lower/data as the VFS root.
    writeFile(lowerPriority / "data/quests_Mod6.txt", "1606, 1, 6, 1, 1\n");
    writeFile(higherPriority / "data/quests_Mod150.txt", "1150, 1, 150, 1, 1\n");
    writeFile(lowerPriority / "data/holodisk_Zeta.txt", "30, FieldNotes\n");
    writeFile(higherPriority / "data/holodisk_Alpha.txt", "10, Intro\n");
    writeFile(lowerPriority / "data/text/english/game/holodisk_Zeta_FieldNotes.msg",
        "{0}{}{Field notes}\n{1}{}{Notes text}\n");
    writeFile(higherPriority / "data/text/english/game/holodisk_Alpha_Intro.msg",
        "{0}{}{Alpha title}\n{1}{}{Alpha text}\n");

    const int slot = makeQuestSlot("Mod6", 1);
    REQUIRE(slot == makeQuestSlot("Mod150", 1));

    const auto run = [&](bool reverseMountOrder, const std::string& expectedQuestMod,
                         const std::string& firstHolodisk, const std::string& secondHolodisk) {
        DataFileSystem files;
        files.addDataPath(base);
        if (reverseMountOrder) {
            files.addDataPath(higherPriority);
            files.addDataPath(lowerPriority);
        } else {
            files.addDataPath(lowerPriority);
            files.addDataPath(higherPriority);
        }

        FissionMessageRegistry messages;
        const auto messageReport = messages.rebuild(files);
        CHECK(messageReport.messagesLoaded == 4);

        FissionPipboyRegistry registry;
        const auto report = registry.rebuild(files, messages);
        REQUIRE(report.collisions.size() == 1);
        const auto quest = registry.findQuest(slot);
        REQUIRE(quest.has_value());
        CHECK(quest->modName == expectedQuestMod);
        const auto holodisks = registry.holodisks();
        REQUIRE(holodisks.size() == 2);
        CHECK(holodisks[0].modName == firstHolodisk);
        CHECK(holodisks[1].modName == secondHolodisk);
    };

    run(false, "Mod6", "Zeta", "Alpha");
    run(true, "Mod150", "Alpha", "Zeta");

    fs::remove_all(root, ec);
}
