#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>

#include "fission/FissionIds.h"
#include "fission/FissionMessageRegistry.h"
#include "resource/DataFileSystem.h"
#include "resource/GameResources.h"

namespace fs = std::filesystem;
using geck::fission::FissionMessageList;
using geck::fission::FissionMessageRegistry;
using geck::fission::MessageBlockType;
using geck::fission::makeMessageBlockBaseId;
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

} // namespace

TEST_CASE("FISSION prototype message files resolve into the matching typed message lists", "[fission][message][proto]")
{
    const fs::path root = testRoot("fission_messages_proto");
    std::error_code ec;
    fs::remove_all(root, ec);

    writeFile(root / "text/english/game/pro_item_testmod.msg",
        "{0}{}{Test Rifle}\n"
        "{1}{}{A test rifle description.}\n");
    writeFile(root / "text/english/game/pro_crit_testmod.msg",
        "{0}{}{Test Critter}\n");

    DataFileSystem files;
    files.addDataPath(root);

    FissionMessageRegistry registry;
    const auto report = registry.rebuild(files);

    CHECK(report.messageFilesScanned == 2);
    CHECK(report.messageFilesLoaded == 2);
    CHECK(report.messagesLoaded == 3);
    CHECK(report.collisions.empty());

    const int itemBase = static_cast<int>(makeMessageBlockBaseId(MessageBlockType::PROTO, "testmod", "item"));
    const auto name = registry.find(FissionMessageList::PROTO_ITEM, itemBase);
    REQUIRE(name.has_value());
    CHECK(name->text == "Test Rifle");
    CHECK(name->modName == "testmod");

    const auto description = registry.find(FissionMessageList::PROTO_ITEM, itemBase + 1);
    REQUIRE(description.has_value());
    CHECK(description->text == "A test rifle description.");

    const int critterBase = static_cast<int>(makeMessageBlockBaseId(MessageBlockType::PROTO, "testmod", "crit"));
    const auto critter = registry.find(FissionMessageList::PROTO_CRITTER, critterBase);
    REQUIRE(critter.has_value());
    CHECK(critter->text == "Test Critter");

    // The same numeric ID in another typed proto list is a separate FISSION message list.
    CHECK_FALSE(registry.find(FissionMessageList::PROTO_ITEM, critterBase).has_value());

    fs::remove_all(root, ec);
}

TEST_CASE("FISSION combined map messages split map and area offsets at 1500", "[fission][message][map]")
{
    const fs::path root = testRoot("fission_messages_map");
    std::error_code ec;
    fs::remove_all(root, ec);

    writeFile(root / "text/english/game/map_demo.msg",
        "{0}{}{Demo map}\n"
        "{1499}{}{Last map entry}\n"
        "{1500}{}{Demo area}\n"
        "{1501}{}{Second area}\n");

    DataFileSystem files;
    files.addDataPath(root);

    FissionMessageRegistry registry;
    const auto report = registry.rebuild(files);
    CHECK(report.messageFilesLoaded == 1);
    CHECK(report.messagesLoaded == 4);

    const int mapBase = static_cast<int>(makeMessageBlockBaseId(MessageBlockType::MAP, "demo", "maps"));
    const int areaBase = static_cast<int>(makeMessageBlockBaseId(MessageBlockType::AREA, "demo", "areas"));

    const auto firstMap = registry.find(FissionMessageList::MAP, mapBase);
    REQUIRE(firstMap.has_value());
    CHECK(firstMap->text == "Demo map");
    CHECK(firstMap->blockType == MessageBlockType::MAP);

    const auto lastMap = registry.find(FissionMessageList::MAP, mapBase + 1499);
    REQUIRE(lastMap.has_value());
    CHECK(lastMap->text == "Last map entry");

    const auto firstArea = registry.find(FissionMessageList::MAP, areaBase);
    REQUIRE(firstArea.has_value());
    CHECK(firstArea->text == "Demo area");
    CHECK(firstArea->blockType == MessageBlockType::AREA);
    CHECK(firstArea->offset == 1500);

    const auto secondArea = registry.find(FissionMessageList::MAP, areaBase + 1);
    REQUIRE(secondArea.has_value());
    CHECK(secondArea->text == "Second area");

    fs::remove_all(root, ec);
}

TEST_CASE("FISSION message registry loads active non-prototype mod message families", "[fission][message][families]")
{
    const fs::path root = testRoot("fission_messages_families");
    std::error_code ec;
    fs::remove_all(root, ec);

    writeFile(root / "text/english/game/combatai_testmod.msg", "{3}{}{Combat AI text}\n");
    writeFile(root / "text/english/game/worldmap_testmod.msg", "{4}{}{World map text}\n");
    writeFile(root / "data/quests_testmod.txt", "100, 0, 900, 1, 2\n");
    writeFile(root / "text/english/game/quests_testmod.msg", "{5}{}{Quest text}\n");
    writeFile(root / "data/holodisk_testmod.txt", "900, journal\n");
    writeFile(root / "text/english/game/holodisk_testmod_journal.msg", "{6}{}{Holodisk text}\n");

    DataFileSystem files;
    files.addDataPath(root);

    FissionMessageRegistry registry;
    const auto report = registry.rebuild(files);
    CHECK(report.messageFilesLoaded == 4);
    CHECK(report.messagesLoaded == 4);

    const int combatAiBase = static_cast<int>(makeMessageBlockBaseId(MessageBlockType::COMBAT_AI, "testmod", "combatai"));
    const int worldMapBase = static_cast<int>(makeMessageBlockBaseId(MessageBlockType::WORLD_MAP, "testmod", "worldmap"));
    const int questsBase = static_cast<int>(makeMessageBlockBaseId(MessageBlockType::QUESTS, "testmod", "quests"));
    const int pipboyBase = static_cast<int>(makeMessageBlockBaseId(MessageBlockType::PIPBOY, "testmod", "journal"));

    REQUIRE(registry.find(FissionMessageList::COMBAT_AI, combatAiBase + 3).has_value());
    CHECK(registry.find(FissionMessageList::COMBAT_AI, combatAiBase + 3)->text == "Combat AI text");
    REQUIRE(registry.find(FissionMessageList::WORLD_MAP, worldMapBase + 4).has_value());
    CHECK(registry.find(FissionMessageList::WORLD_MAP, worldMapBase + 4)->text == "World map text");
    REQUIRE(registry.find(FissionMessageList::QUESTS, questsBase + 5).has_value());
    CHECK(registry.find(FissionMessageList::QUESTS, questsBase + 5)->text == "Quest text");
    REQUIRE(registry.find(FissionMessageList::PIPBOY, pipboyBase + 6).has_value());
    CHECK(registry.find(FissionMessageList::PIPBOY, pipboyBase + 6)->text == "Holodisk text");

    fs::remove_all(root, ec);
}

TEST_CASE("FISSION message collisions keep the later filename entry without changing IDs", "[fission][message][collision]")
{
    const fs::path root = testRoot("fission_messages_collision");
    std::error_code ec;
    fs::remove_all(root, ec);

    REQUIRE(makeMessageBlockBaseId(MessageBlockType::MAP, "mod000150", "maps")
        == makeMessageBlockBaseId(MessageBlockType::MAP, "mod000181", "maps"));

    writeFile(root / "text/english/game/map_mod000150.msg", "{0}{}{First file}\n");
    writeFile(root / "text/english/game/map_mod000181.msg", "{0}{}{Second file}\n");

    DataFileSystem files;
    files.addDataPath(root);

    FissionMessageRegistry registry;
    const auto report = registry.rebuild(files);
    REQUIRE(report.collisions.size() == 1);
    CHECK(report.collisions.front().replacementModName == "mod000181");

    const int base = static_cast<int>(makeMessageBlockBaseId(MessageBlockType::MAP, "mod000150", "maps"));
    const auto winner = registry.find(FissionMessageList::MAP, base);
    REQUIRE(winner.has_value());
    CHECK(winner->modName == "mod000181");
    CHECK(winner->text == "Second file");

    fs::remove_all(root, ec);
}

TEST_CASE("GameResources lazily resolves FISSION prototype messages", "[fission][message][resolution]")
{
    const fs::path root = testRoot("fission_messages_game_resources");
    std::error_code ec;
    fs::remove_all(root, ec);

    writeFile(root / "text/english/game/pro_item_testmod.msg", "{0}{}{Resolved through GameResources}\n");

    GameResources resources;
    resources.files().addDataPath(root);

    const int base = static_cast<int>(makeMessageBlockBaseId(MessageBlockType::PROTO, "testmod", "item"));
    const auto resolved = resources.fissionProtoMessage(geck::Pro::OBJECT_TYPE::ITEM, base);
    REQUIRE(resolved.has_value());
    CHECK(resolved->text == "Resolved through GameResources");

    fs::remove_all(root, ec);
}

TEST_CASE("FISSION message registry honors mounted file overrides for the same path", "[fission][message][load-order]")
{
    const fs::path base = testRoot("fission_messages_overlay_base");
    const fs::path overlay = testRoot("fission_messages_overlay_mod");
    std::error_code ec;
    fs::remove_all(base, ec);
    fs::remove_all(overlay, ec);

    writeFile(base / "text/english/game/pro_item_testmod.msg", "{0}{}{Base message}\n");
    writeFile(overlay / "text/english/game/pro_item_testmod.msg", "{0}{}{Overlay message}\n");

    DataFileSystem files;
    files.addDataPath(base);
    files.addDataPath(overlay);

    FissionMessageRegistry registry;
    const auto report = registry.rebuild(files);
    CHECK(report.messageFilesLoaded == 1);
    CHECK(report.collisions.empty());

    const int baseId = static_cast<int>(makeMessageBlockBaseId(MessageBlockType::PROTO, "testmod", "item"));
    const auto message = registry.find(FissionMessageList::PROTO_ITEM, baseId);
    REQUIRE(message.has_value());
    CHECK(message->text == "Overlay message");
    CHECK(message->sourceMount == overlay);

    fs::remove_all(base, ec);
    fs::remove_all(overlay, ec);
}

TEST_CASE("FISSION message ID collisions follow mounted-source order across distinct filenames", "[fission][message][load-order]")
{
    const fs::path lower = testRoot("fission_messages_order_lower");
    const fs::path higher = testRoot("fission_messages_order_higher");
    std::error_code ec;
    fs::remove_all(lower, ec);
    fs::remove_all(higher, ec);

    REQUIRE(makeMessageBlockBaseId(MessageBlockType::MAP, "mod000150", "maps")
        == makeMessageBlockBaseId(MessageBlockType::MAP, "mod000181", "maps"));

    // The lower mount is an installed game's loose data root, so its files are
    // exposed without a data/ prefix. The higher mount keeps data/ in its VFS
    // paths. The higher-priority filename also sorts first alphabetically.
    // Mounted-source order must still make it the final definition.
    writeFile(lower / "master.dat", "");
    writeFile(lower / "data/text/english/game/map_mod000181.msg", "{0}{}{Lower-priority message}\n");
    writeFile(higher / "data/text/english/game/map_mod000150.msg", "{0}{}{Higher-priority message}\n");

    DataFileSystem files;
    files.addDataPath(lower);
    files.addDataPath(higher);

    FissionMessageRegistry registry;
    const auto report = registry.rebuild(files);
    REQUIRE(report.collisions.size() == 1);
    CHECK(report.collisions.front().previousModName == "mod000181");
    CHECK(report.collisions.front().replacementModName == "mod000150");

    const int baseId = static_cast<int>(makeMessageBlockBaseId(MessageBlockType::MAP, "mod000150", "maps"));
    const auto message = registry.find(FissionMessageList::MAP, baseId);
    REQUIRE(message.has_value());
    CHECK(message->modName == "mod000150");
    CHECK(message->text == "Higher-priority message");
    CHECK(message->sourceMount == higher);

    DataFileSystem reversedFiles;
    reversedFiles.addDataPath(higher);
    reversedFiles.addDataPath(lower);
    FissionMessageRegistry reversedRegistry;
    const auto reversedReport = reversedRegistry.rebuild(reversedFiles);
    REQUIRE(reversedReport.collisions.size() == 1);
    CHECK(reversedReport.collisions.front().previousModName == "mod000150");
    CHECK(reversedReport.collisions.front().replacementModName == "mod000181");
    const auto reversedMessage = reversedRegistry.find(FissionMessageList::MAP, baseId);
    REQUIRE(reversedMessage.has_value());
    CHECK(reversedMessage->modName == "mod000181");
    CHECK(reversedMessage->text == "Lower-priority message");
    CHECK(reversedMessage->sourceMount == lower / "data");

    fs::remove_all(lower, ec);
    fs::remove_all(higher, ec);
}

TEST_CASE("FISSION quest message metadata follows mounted-source order", "[fission][message][load-order][quests]")
{
    const fs::path lower = testRoot("fission_quest_messages_order_lower");
    const fs::path higher = testRoot("fission_quest_messages_order_higher");
    std::error_code ec;
    fs::remove_all(lower, ec);
    fs::remove_all(higher, ec);

    REQUIRE(makeMessageBlockBaseId(MessageBlockType::QUESTS, "mod000005", "quests")
        == makeMessageBlockBaseId(MessageBlockType::QUESTS, "mod000634", "quests"));

    // The lower mount exposes its loose data root without a data/ prefix;
    // the higher mount retains data/ in its VFS paths. Filenames sort in the
    // opposite order to their mounts.
    writeFile(lower / "master.dat", "");
    writeFile(lower / "data/quests_mod000634.txt", "100, 0, 900, 1, 2\n");
    writeFile(lower / "data/text/english/game/quests_mod000634.msg", "{0}{}{Lower-priority quest}\n");
    writeFile(higher / "data/quests_mod000005.txt", "101, 0, 901, 1, 2\n");
    writeFile(higher / "data/text/english/game/quests_mod000005.msg", "{0}{}{Higher-priority quest}\n");

    DataFileSystem files;
    files.addDataPath(lower);
    files.addDataPath(higher);

    FissionMessageRegistry registry;
    const auto report = registry.rebuild(files);
    REQUIRE(report.collisions.size() == 1);
    CHECK(report.collisions.front().previousModName == "mod000634");
    CHECK(report.collisions.front().replacementModName == "mod000005");

    const int baseId = static_cast<int>(makeMessageBlockBaseId(
        MessageBlockType::QUESTS, "mod000005", "quests"));
    const auto message = registry.find(FissionMessageList::QUESTS, baseId);
    REQUIRE(message.has_value());
    CHECK(message->modName == "mod000005");
    CHECK(message->text == "Higher-priority quest");
    CHECK(message->sourceMount == higher);

    fs::remove_all(lower, ec);
    fs::remove_all(higher, ec);
}

TEST_CASE("FISSION message parser follows brace-delimited stream fields", "[fission][message][format]")
{
    const fs::path root = testRoot("fission_messages_stream_format");
    std::error_code ec;
    fs::remove_all(root, ec);

    // FISSION scans for the next opening brace rather than requiring one
    // complete message per physical line.
    writeFile(root / "text/english/game/worldmap_streammod.msg",
        "# comment before first entry\n"
        "{+0}{}{First entry}{1}{audio_name}{Second entry}\n");

    DataFileSystem files;
    files.addDataPath(root);

    FissionMessageRegistry registry;
    const auto report = registry.rebuild(files);
    CHECK(report.messageFilesLoaded == 1);
    CHECK(report.messagesLoaded == 2);
    CHECK(report.malformedMessageLines == 0);

    const int base = static_cast<int>(makeMessageBlockBaseId(
        MessageBlockType::WORLD_MAP, "streammod", "worldmap"));
    const auto first = registry.find(FissionMessageList::WORLD_MAP, base);
    REQUIRE(first.has_value());
    CHECK(first->text == "First entry");
    CHECK(first->audio.empty());

    const auto second = registry.find(FissionMessageList::WORLD_MAP, base + 1);
    REQUIRE(second.has_value());
    CHECK(second->audio == "audio_name");
    CHECK(second->text == "Second entry");

    fs::remove_all(root, ec);
}

TEST_CASE("FISSION message parser stops at the first malformed entry", "[fission][message][format]")
{
    const fs::path root = testRoot("fission_messages_malformed");
    std::error_code ec;
    fs::remove_all(root, ec);

    writeFile(root / "text/english/game/worldmap_badmod.msg",
        "{0}{}{Valid before error}\n"
        "{not-a-number}{}{Invalid number}\n"
        "{2}{}{Must not be loaded}\n");

    DataFileSystem files;
    files.addDataPath(root);

    FissionMessageRegistry registry;
    const auto report = registry.rebuild(files);
    CHECK(report.messagesLoaded == 1);
    CHECK(report.malformedMessageLines == 1);

    const int base = static_cast<int>(makeMessageBlockBaseId(
        MessageBlockType::WORLD_MAP, "badmod", "worldmap"));
    CHECK(registry.find(FissionMessageList::WORLD_MAP, base).has_value());
    CHECK_FALSE(registry.find(FissionMessageList::WORLD_MAP, base + 2).has_value());

    fs::remove_all(root, ec);
}

TEST_CASE("GameResources preserves the selected FISSION message language after cache clearing", "[fission][message][language]")
{
    const fs::path root = testRoot("fission_messages_language");
    std::error_code ec;
    fs::remove_all(root, ec);

    writeFile(root / "text/english/game/pro_item_langmod.msg", "{0}{}{English text}\n");
    writeFile(root / "text/french/game/pro_item_langmod.msg", "{0}{}{Texte français}\n");

    GameResources resources;
    resources.files().addDataPath(root);
    const auto report = resources.rebuildFissionMessageRegistry("french");
    CHECK(report.messagesLoaded == 1);

    const int base = static_cast<int>(makeMessageBlockBaseId(MessageBlockType::PROTO, "langmod", "item"));
    auto resolved = resources.fissionProtoMessage(geck::Pro::OBJECT_TYPE::ITEM, base);
    REQUIRE(resolved.has_value());
    CHECK(resolved->text == "Texte français");

    resources.clearCaches();
    resolved = resources.fissionProtoMessage(geck::Pro::OBJECT_TYPE::ITEM, base);
    REQUIRE(resolved.has_value());
    CHECK(resolved->text == "Texte français");

    fs::remove_all(root, ec);
}
