#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>

#include "fission/FissionAiRegistry.h"
#include "fission/FissionIds.h"
#include "resource/AiTxtLoader.h"
#include "resource/DataFileSystem.h"
#include "resource/GameResources.h"

namespace fs = std::filesystem;
using geck::fission::FissionAiRegistry;
using geck::fission::makeCombatAiPacketNumber;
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

std::string packetSection(const std::string& name, int packetNum, bool includePacketNum = true)
{
    std::string text = "[" + name + "]\n";
    if (includePacketNum) {
        text += "packet_num=" + std::to_string(packetNum) + "\n";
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

} // namespace

TEST_CASE("FISSION AI registry loads complete vanilla packets and skips incomplete sections", "[fission][ai][vanilla]")
{
    const fs::path root = testRoot("fission_ai_vanilla");
    std::error_code ec;
    fs::remove_all(root, ec);

    writeFile(root / "ai.txt",
        packetSection("Aggressive", 12)
        + "[Incomplete]\n"
        + "packet_num=13\n"
        + "aggression=9\n");

    DataFileSystem files;
    files.addDataPath(root);

    FissionAiRegistry registry;
    const auto report = registry.rebuild(files);

    CHECK(report.vanillaFileFound);
    CHECK(report.vanillaFilePath == fs::path("ai.txt"));
    CHECK(report.vanillaSectionsScanned == 2);
    CHECK(report.vanillaPacketsLoaded == 1);
    CHECK(report.modFilesScanned == 0);
    CHECK(report.malformedSections == 1);

    const auto* packet = registry.findByPacketNum(12);
    REQUIRE(packet != nullptr);
    CHECK(packet->vanilla);
    CHECK(packet->modName.empty());
    CHECK(packet->packet.name == "Aggressive");
    CHECK(packet->packet.aggression == 4);
    CHECK(packet->packet.secondaryFreq == 5);
    CHECK(packet->packet.disposition == "aggressive");
    CHECK(packet->packet.runAwayMode == "never");
    CHECK(packet->packet.areaAttackMode == "sometimes");
    CHECK(packet->packet.bestWeapon == "ranged");
    CHECK(packet->packet.distance == "snipe");
    CHECK(packet->fields.at("max_dist") == "10");
    CHECK(packet->fields.at("run_start") == "1");
    CHECK(registry.findByPacketNum(13) == nullptr);
    CHECK(report.entriesLoaded == 1);

    fs::remove_all(root, ec);
}

TEST_CASE("FISSION AI registry hashes mod packets from the filename and section", "[fission][ai][mod]")
{
    const fs::path root = testRoot("fission_ai_mod");
    std::error_code ec;
    fs::remove_all(root, ec);

    writeFile(root / "ai.txt", packetSection("Vanilla", 5));
    // Mod packet_num is ignored by FISSION; its identity comes from the filename
    // and section name, even when packet_num deliberately names a vanilla slot.
    writeFile(root / "ai_TestMod.txt", packetSection("Custom Behaviour", 5));

    DataFileSystem files;
    files.addDataPath(root);

    FissionAiRegistry registry;
    const auto report = registry.rebuild(files);
    const int expected = makeCombatAiPacketNumber("TestMod", "Custom Behaviour");

    CHECK(report.vanillaPacketsLoaded == 1);
    CHECK(report.modFilesScanned == 1);
    CHECK(report.modSectionsScanned == 1);
    CHECK(report.modPacketsLoaded == 1);
    CHECK(report.collisions.empty());

    const auto* packet = registry.findByPacketNum(expected);
    REQUIRE(packet != nullptr);
    CHECK_FALSE(packet->vanilla);
    CHECK(packet->modName == "TestMod");
    CHECK(packet->packet.packetNum == expected);
    CHECK(packet->packet.name == "Custom Behaviour");
    CHECK(packet->sourcePath == fs::path("ai_TestMod.txt"));
    CHECK(packet->messageBlockBaseId == geck::fission::makeMessageBlockBaseId(
        geck::fission::MessageBlockType::COMBAT_AI, "TestMod", "combatai"));
    CHECK(registry.findByName("testmod", "custom behaviour") == packet);

    fs::remove_all(root, ec);
}

TEST_CASE("FISSION AI registry keeps the first packet-number definition", "[fission][ai][collision]")
{
    const fs::path root = testRoot("fission_ai_collision");
    std::error_code ec;
    fs::remove_all(root, ec);

    const int collisionNum = makeCombatAiPacketNumber("CollisionMod", "Mod Packet");
    writeFile(root / "ai.txt", packetSection("Vanilla Winner", collisionNum));
    writeFile(root / "ai_CollisionMod.txt", packetSection("Mod Packet", 123));

    DataFileSystem files;
    files.addDataPath(root);

    FissionAiRegistry registry;
    const auto report = registry.rebuild(files);

    REQUIRE(report.collisions.size() == 1);
    CHECK(report.collisions.front().packetNum == collisionNum);
    CHECK(report.collisions.front().existingName == "Vanilla Winner");
    CHECK(report.collisions.front().rejectedName == "Mod Packet");
    CHECK(report.collisions.front().existingModName.empty());
    CHECK(report.collisions.front().rejectedModName == "CollisionMod");
    CHECK(report.vanillaPacketsLoaded == 1);
    CHECK(report.modPacketsLoaded == 0);

    const auto* winner = registry.findByPacketNum(collisionNum);
    REQUIRE(winner != nullptr);
    CHECK(winner->packet.name == "Vanilla Winner");
    CHECK(registry.findByName("CollisionMod", "Mod Packet") == nullptr);

    fs::remove_all(root, ec);
}

TEST_CASE("FISSION AI sections are processed in case-insensitive dictionary order", "[fission][ai][ordering]")
{
    const fs::path root = testRoot("fission_ai_section_order");
    std::error_code ec;
    fs::remove_all(root, ec);

    writeFile(root / "ai.txt",
        packetSection("Zulu", 77)
        + packetSection("alpha", 77));

    DataFileSystem files;
    files.addDataPath(root);

    FissionAiRegistry registry;
    const auto report = registry.rebuild(files);

    REQUIRE(report.collisions.size() == 1);
    CHECK(report.collisions.front().existingName == "alpha");
    CHECK(report.collisions.front().rejectedName == "Zulu");
    const auto* winner = registry.findByPacketNum(77);
    REQUIRE(winner != nullptr);
    CHECK(winner->packet.name == "alpha");

    fs::remove_all(root, ec);
}

TEST_CASE("GameResources exposes mod AI packets through loadAiTxt and rebuilds after cache clearing", "[fission][ai][resources]")
{
    const fs::path root = testRoot("fission_ai_game_resources");
    std::error_code ec;
    fs::remove_all(root, ec);

    // Keep the vanilla section deliberately small: the ordinary editor reader
    // remains lenient for non-FISSION game data, while mod sections use the
    // engine's full required-field validation.
    writeFile(root / "ai.txt", "[Vanilla]\npacket_num=6\naggression=2\n");
    writeFile(root / "ai_ResourceMod.txt", packetSection("Resource Packet", 99));

    GameResources resources;
    resources.files().addDataPath(root);

    const int modPacketNum = makeCombatAiPacketNumber("ResourceMod", "Resource Packet");
    geck::AiTxt packets = geck::resource::loadAiTxt(resources);
    REQUIRE(packets.byPacketNum(6) != nullptr);
    CHECK(packets.byPacketNum(6)->name == "Vanilla");
    REQUIRE(packets.byPacketNum(modPacketNum) != nullptr);
    CHECK(packets.byPacketNum(modPacketNum)->name == "Resource Packet");

    const auto registered = resources.fissionAiPacketByName("resourcemod", "resource packet");
    REQUIRE(registered.has_value());
    CHECK(registered->packet.packetNum == modPacketNum);

    writeFile(root / "ai_ResourceMod.txt", packetSection("Updated Packet", 99));
    resources.files().refresh();
    resources.clearCaches();

    const int updatedPacketNum = makeCombatAiPacketNumber("ResourceMod", "Updated Packet");
    CHECK_FALSE(resources.fissionAiPacket(modPacketNum).has_value());
    const auto rebuilt = resources.fissionAiPacket(updatedPacketNum);
    REQUIRE(rebuilt.has_value());
    CHECK(rebuilt->packet.name == "Updated Packet");

    fs::remove_all(root, ec);
}


TEST_CASE("FISSION AI mod files are processed in mounted-source order", "[fission][ai][ordering]")
{
    const fs::path lower = testRoot("fission_ai_file_order_lower");
    const fs::path higher = testRoot("fission_ai_file_order_higher");
    std::error_code ec;
    fs::remove_all(lower, ec);
    fs::remove_all(higher, ec);

    const int lowerPacketNum = makeCombatAiPacketNumber("Mod89", "Shared Packet");
    const int higherPacketNum = makeCombatAiPacketNumber("Mod100", "Shared Packet");
    REQUIRE(lowerPacketNum == higherPacketNum);

    writeFile(lower / "ai.txt", packetSection("Vanilla", 4));
    // Alphabetically, Mod100 sorts before Mod89. Mount priority must win:
    // the lower-priority source is processed first, then the higher-priority one.
    writeFile(lower / "ai_Mod89.txt", packetSection("Shared Packet", 1));
    writeFile(higher / "ai_Mod100.txt", packetSection("Shared Packet", 2));

    DataFileSystem files;
    files.addDataPath(lower);
    files.addDataPath(higher);

    FissionAiRegistry registry;
    const auto report = registry.rebuild(files);

    REQUIRE(report.collisions.size() == 1);
    CHECK(report.collisions.front().existingModName == "Mod89");
    CHECK(report.collisions.front().rejectedModName == "Mod100");
    const auto* winner = registry.findByPacketNum(lowerPacketNum);
    REQUIRE(winner != nullptr);
    CHECK(winner->modName == "Mod89");
    CHECK(winner->sourcePath == fs::path("ai_Mod89.txt"));

    DataFileSystem reversedFiles;
    reversedFiles.addDataPath(higher);
    reversedFiles.addDataPath(lower);
    FissionAiRegistry reversedRegistry;
    const auto reversedReport = reversedRegistry.rebuild(reversedFiles);
    REQUIRE(reversedReport.collisions.size() == 1);
    CHECK(reversedReport.collisions.front().existingModName == "Mod100");
    CHECK(reversedReport.collisions.front().rejectedModName == "Mod89");
    const auto* reversedWinner = reversedRegistry.findByPacketNum(lowerPacketNum);
    REQUIRE(reversedWinner != nullptr);
    CHECK(reversedWinner->modName == "Mod100");

    fs::remove_all(lower, ec);
    fs::remove_all(higher, ec);
}

TEST_CASE("FISSION AI registry does not load mod packets without vanilla ai.txt", "[fission][ai][missing]")
{
    const fs::path root = testRoot("fission_ai_missing_vanilla");
    std::error_code ec;
    fs::remove_all(root, ec);

    writeFile(root / "ai_ModOnly.txt", packetSection("Mod Only", 1));

    DataFileSystem files;
    files.addDataPath(root);

    FissionAiRegistry registry;
    const auto report = registry.rebuild(files);
    CHECK_FALSE(report.vanillaFileFound);
    CHECK_FALSE(report.error.empty());
    CHECK(report.modFilesScanned == 0);
    CHECK(report.entriesLoaded == 0);

    fs::remove_all(root, ec);
}
