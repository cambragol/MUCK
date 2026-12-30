#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>

#include "fission/FissionIds.h"
#include "fission/FissionPartyRegistry.h"
#include "resource/DataFileSystem.h"
#include "resource/GameResources.h"

namespace fs = std::filesystem;
using geck::fission::FissionPartyMemberCollision;
using geck::fission::FissionPartyRegistry;
using geck::fission::makePartyMemberStableId;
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

TEST_CASE("FISSION party registry reads contiguous vanilla sections and companion settings", "[fission][party][registry][vanilla]")
{
    const fs::path root = testRoot("fission_party_vanilla");
    std::error_code ec;
    fs::remove_all(root, ec);

    writeFile(root / "data/party.txt",
        "[Party Member 0]\n"
        "party_member_pid=0\n"
        "[Party Member 1]\n"
        "party_member_pid=100\n"
        "area_attack_mode=be_sure, sometimes\n"
        "attack_who=whoever_attacks_me, strongest\n"
        "best_weapon=melee, ranged\n"
        "chem_use=clean, stimpaks\n"
        "distance=stay_close, charge\n"
        "run_away_mode=none, coward\n"
        "disposition=defensive, aggressive\n"
        "level_up_every=0x3\n"
        "level_minimum=4\n"
        "level_pids=101, 102, 103, 104, 105, 106, 107\n"
        "[Party Member 3]\n"
        "party_member_pid=999\n");

    DataFileSystem files;
    files.addDataPath(root);
    FissionPartyRegistry registry;
    const auto report = registry.rebuild(files);

    CHECK(report.vanillaFileFound);
    CHECK(report.vanillaEntriesLoaded == 2);
    CHECK(report.modFilesScanned == 0);
    REQUIRE(registry.entries().size() == 2);

    const auto* vanilla = registry.findByPid(100);
    REQUIRE(vanilla != nullptr);
    CHECK(vanilla->vanilla);
    CHECK(vanilla->sectionIndex == 1);
    CHECK(vanilla->sectionName == "Party Member 1");
    CHECK(vanilla->stableId == 0);
    CHECK(vanilla->areaAttackModes == std::vector<std::string>{"be_sure", "sometimes"});
    CHECK(vanilla->attackWho == std::vector<std::string>{"whoever_attacks_me", "strongest"});
    CHECK(vanilla->bestWeapons == std::vector<std::string>{"melee", "ranged"});
    CHECK(vanilla->chemUse == std::vector<std::string>{"clean", "stimpaks"});
    CHECK(vanilla->distances == std::vector<std::string>{"stay_close", "charge"});
    CHECK(vanilla->runAwayModes == std::vector<std::string>{"none", "coward"});
    CHECK(vanilla->dispositions == std::vector<std::string>{"defensive", "aggressive"});
    CHECK(vanilla->hasLevelUpEvery);
    CHECK(vanilla->levelUpEvery == 3);
    CHECK(vanilla->hasLevelMinimum);
    CHECK(vanilla->levelMinimum == 4);
    CHECK(vanilla->levelPids == std::vector<int>{101, 102, 103, 104, 105, 106});
    CHECK(registry.findByPid(999) == nullptr); // Section 2 is absent, so section 3 is never read.

    fs::remove_all(root, ec);
}

TEST_CASE("FISSION party registry assigns stable IDs and parses mod companion definitions", "[fission][party][registry][mod]")
{
    const fs::path root = testRoot("fission_party_mod");
    std::error_code ec;
    fs::remove_all(root, ec);

    writeFile(root / "data/party.txt",
        "[Party Member 0]\nparty_member_pid=0\n"
        "[Party Member 1]\nparty_member_pid=100\n");
    writeFile(root / "data/party_ExampleMod.txt",
        "[Party Member 0]\n"
        "party_member_pid=200\n"
        "area_attack_mode=sometimes, be_sure\n"
        "level_up_every=5\n"
        "level_pids=201, 202\n"
        "[Party Member 1]\n"
        "party_member_pid=201\n");

    DataFileSystem files;
    files.addDataPath(root);
    FissionPartyRegistry registry;
    const auto report = registry.rebuild(files);

    CHECK(report.vanillaEntriesLoaded == 2);
    CHECK(report.modFilesScanned == 1);
    CHECK(report.modSectionsScanned == 2);
    CHECK(report.modEntriesLoaded == 2);
    CHECK(report.collisions.empty());

    const uint32_t stableId = makePartyMemberStableId("ExampleMod", "Party Member 0");
    const auto* companion = registry.findByStableId(stableId);
    REQUIRE(companion != nullptr);
    CHECK(companion->pid == 200);
    CHECK_FALSE(companion->vanilla);
    CHECK(companion->modName == "ExampleMod");
    CHECK(companion->sourcePath == fs::path("data/party_ExampleMod.txt"));
    CHECK(companion->areaAttackModes == std::vector<std::string>{"sometimes", "be_sure"});
    CHECK(companion->hasLevelUpEvery);
    CHECK(companion->levelUpEvery == 5);
    CHECK_FALSE(companion->hasLevelMinimum);
    CHECK(companion->levelPids == std::vector<int>{201, 202});

    const auto* second = registry.findByPid(201);
    REQUIRE(second != nullptr);
    CHECK(second->sectionIndex == 1);
    CHECK(second->stableId == makePartyMemberStableId("ExampleMod", "Party Member 1"));

    fs::remove_all(root, ec);
}

TEST_CASE("FISSION party registry overrides vanilla and mod PIDs while preserving slot identity", "[fission][party][registry][pid]")
{
    const fs::path root = testRoot("fission_party_pid_checks");
    std::error_code ec;
    fs::remove_all(root, ec);

    writeFile(root / "data/party.txt",
        "[Party Member 0]\nparty_member_pid=77\n"
        "[Party Member 1]\nparty_member_pid=100\narea_attack_mode=vanilla\n");
    writeFile(root / "data/party_alpha.txt",
        "[Party Member 0]\nparty_member_pid=100\narea_attack_mode=alpha_vanilla_override\n"
        "[Party Member 1]\nparty_member_pid=77\narea_attack_mode=alpha_mod_entry\n");
    writeFile(root / "data/party_beta.txt",
        "[Party Member 0]\nparty_member_pid=77\narea_attack_mode=beta_mod_override\n");

    DataFileSystem files;
    files.addDataPath(root);
    FissionPartyRegistry registry;
    const auto report = registry.rebuild(files);

    CHECK(report.modFilesScanned == 2);
    CHECK(report.modSectionsScanned == 3);
    CHECK(report.modEntriesLoaded == 1);
    CHECK(report.vanillaPidOverrides == 1);
    CHECK(report.modPidOverrides == 1);
    CHECK(report.duplicatePidsRejected == 0);
    CHECK(report.stableIdCollisions == 0);
    CHECK(report.collisions.empty());

    // Section zero is a dummy and is not a vanilla PID collision target.
    const auto* dummyPidMod = registry.findByStableId(makePartyMemberStableId("alpha", "Party Member 1"));
    REQUIRE(dummyPidMod != nullptr);
    CHECK(dummyPidMod->pid == 77);
    CHECK(dummyPidMod->vanilla == false);
    CHECK(dummyPidMod->sectionName == "Party Member 1");
    CHECK(dummyPidMod->stableId == makePartyMemberStableId("alpha", "Party Member 1"));
    CHECK(dummyPidMod->modName == "alpha");
    CHECK(dummyPidMod->overrideModName == "beta");
    CHECK(dummyPidMod->overrideSourcePath.filename() == "party_beta.txt");
    CHECK(dummyPidMod->areaAttackModes == std::vector<std::string>{"beta_mod_override"});
    CHECK(registry.findByPid(77) == dummyPidMod);

    // A vanilla PID keeps its original vanilla section/slot while its description changes.
    const auto* vanillaOverride = registry.findByPid(100);
    REQUIRE(vanillaOverride != nullptr);
    CHECK(vanillaOverride->vanilla);
    CHECK(vanillaOverride->sectionIndex == 1);
    CHECK(vanillaOverride->stableId == 0);
    CHECK(vanillaOverride->modName.empty());
    CHECK(vanillaOverride->overrideModName == "alpha");
    CHECK(vanillaOverride->overrideSourcePath.filename() == "party_alpha.txt");
    CHECK(vanillaOverride->areaAttackModes == std::vector<std::string>{"alpha_vanilla_override"});

    fs::remove_all(root, ec);
}

TEST_CASE("FISSION party registry applies mounted-source precedence instead of filename order", "[fission][party][registry][load-order]")
{
    const fs::path root = testRoot("fission_party_mount_order");
    const fs::path base = root / "base";
    const fs::path lower = root / "lower";
    const fs::path higher = root / "higher";
    std::error_code ec;
    fs::remove_all(root, ec);

    writeFile(base / "data/party.txt", "[Party Member 0]\nparty_member_pid=0\n");
    writeFile(lower / "data/party_Zeta.txt",
        "[Party Member 0]\nparty_member_pid=700\narea_attack_mode=from_zeta\n");
    writeFile(higher / "data/party_alpha.txt",
        "[Party Member 0]\nparty_member_pid=700\narea_attack_mode=from_alpha\n");

    DataFileSystem files;
    files.addDataPath(base);
    files.addDataPath(lower);
    files.addDataPath(higher);
    FissionPartyRegistry registry;
    const auto report = registry.rebuild(files);

    CHECK(report.modFilesScanned == 2);
    CHECK(report.modEntriesLoaded == 1);
    CHECK(report.modPidOverrides == 1);
    const auto* winner = registry.findByPid(700);
    REQUIRE(winner != nullptr);
    CHECK(winner->modName == "Zeta");
    CHECK(winner->overrideModName == "alpha");
    CHECK(winner->overrideSourcePath.filename() == "party_alpha.txt");
    CHECK(winner->areaAttackModes == std::vector<std::string>{"from_alpha"});
    CHECK(winner->stableId == makePartyMemberStableId("Zeta", "Party Member 0"));

    DataFileSystem reversedFiles;
    reversedFiles.addDataPath(base);
    reversedFiles.addDataPath(higher);
    reversedFiles.addDataPath(lower);
    FissionPartyRegistry reversedRegistry;
    const auto reversedReport = reversedRegistry.rebuild(reversedFiles);
    CHECK(reversedReport.modEntriesLoaded == 1);
    CHECK(reversedReport.modPidOverrides == 1);
    const auto* reversedWinner = reversedRegistry.findByPid(700);
    REQUIRE(reversedWinner != nullptr);
    CHECK(reversedWinner->modName == "alpha");
    CHECK(reversedWinner->overrideModName == "Zeta");
    CHECK(reversedWinner->overrideSourcePath.filename() == "party_Zeta.txt");
    CHECK(reversedWinner->areaAttackModes == std::vector<std::string>{"from_zeta"});
    CHECK(reversedWinner->stableId == makePartyMemberStableId("alpha", "Party Member 0"));

    fs::remove_all(root, ec);
}

TEST_CASE("FISSION party registry rejects stable-ID collisions in case-insensitive file order within a mount", "[fission][party][registry][collision]")
{
    const fs::path root = testRoot("fission_party_stable_collision");
    std::error_code ec;
    fs::remove_all(root, ec);

    writeFile(root / "data/party.txt", "[Party Member 0]\nparty_member_pid=0\n");
    // These two (modName, section) pairs intentionally collide under FISSION's
    // normalized case-insensitive DJB2 key. m12... sorts before m145... within the mount.
    writeFile(root / "data/party_m14591p5a.txt", "[Party Member 0]\nparty_member_pid=301\n");
    writeFile(root / "data/party_m12w91p5a.txt", "[Party Member 0]\nparty_member_pid=300\n");

    const uint32_t firstId = makePartyMemberStableId("m12w91p5a", "Party Member 0");
    const uint32_t secondId = makePartyMemberStableId("m14591p5a", "Party Member 0");
    REQUIRE(firstId == secondId);

    DataFileSystem files;
    files.addDataPath(root);
    FissionPartyRegistry registry;
    const auto report = registry.rebuild(files);

    CHECK(report.modEntriesLoaded == 1);
    CHECK(report.stableIdCollisions == 1);
    REQUIRE(report.collisions.size() == 1);
    CHECK(report.collisions.front().kind == FissionPartyMemberCollision::Kind::StableId);
    CHECK(report.collisions.front().existingModName == "m12w91p5a");
    CHECK(report.collisions.front().rejectedModName == "m14591p5a");
    const auto* winner = registry.findByStableId(firstId);
    REQUIRE(winner != nullptr);
    CHECK(winner->pid == 300);

    fs::remove_all(root, ec);
}

TEST_CASE("FISSION party registry matches FISSION filename parsing and first-dot mod names", "[fission][party][registry][filename]")
{
    const fs::path root = testRoot("fission_party_filename");
    std::error_code ec;
    fs::remove_all(root, ec);

    writeFile(root / "data/party.txt", "[Party Member 0]\nparty_member_pid=0\n");
    writeFile(root / "data/party_Foo.Bar.txt", "[Party Member 0]\nparty_member_pid=400\n");

    DataFileSystem files;
    files.addDataPath(root);
    FissionPartyRegistry registry;
    const auto report = registry.rebuild(files);

    CHECK(report.modEntriesLoaded == 1);
    const auto* companion = registry.findByStableId(makePartyMemberStableId("Foo", "Party Member 0"));
    REQUIRE(companion != nullptr);
    CHECK(companion->modName == "Foo");

    fs::remove_all(root, ec);
}

TEST_CASE("FISSION party registry is accessible through GameResources and rebuilds after cache clear", "[fission][party][registry][resolution]")
{
    const fs::path root = testRoot("fission_party_game_resources");
    std::error_code ec;
    fs::remove_all(root, ec);

    writeFile(root / "data/party.txt", "[Party Member 0]\nparty_member_pid=0\n");
    writeFile(root / "data/party_tools.txt", "[Party Member 0]\nparty_member_pid=500\narea_attack_mode=always\n");

    GameResources resources;
    resources.files().addDataPath(root);

    const uint32_t stableId = makePartyMemberStableId("tools", "Party Member 0");
    const auto resolved = resources.fissionPartyMemberByStableId(stableId);
    REQUIRE(resolved.has_value());
    CHECK(resolved->pid == 500);
    CHECK(resolved->areaAttackModes == std::vector<std::string>{"always"});
    const auto byPid = resources.fissionPartyMemberByPid(500);
    REQUIRE(byPid.has_value());
    CHECK(byPid->stableId == stableId);

    writeFile(root / "data/party_tools.txt", "[Party Member 0]\nparty_member_pid=501\narea_attack_mode=never\n");
    resources.files().refresh();
    resources.clearCaches();

    const auto rebuilt = resources.fissionPartyMemberByStableId(stableId);
    REQUIRE(rebuilt.has_value());
    CHECK(rebuilt->pid == 501);
    CHECK(rebuilt->areaAttackModes == std::vector<std::string>{"never"});

    fs::remove_all(root, ec);
}

TEST_CASE("FISSION party registry reports a missing required vanilla party file", "[fission][party][registry][errors]")
{
    const fs::path root = testRoot("fission_party_missing_base");
    std::error_code ec;
    fs::remove_all(root, ec);

    DataFileSystem files;
    files.addDataPath(root);
    FissionPartyRegistry registry;
    const auto report = registry.rebuild(files);

    CHECK_FALSE(report.vanillaFileFound);
    CHECK_FALSE(report.error.empty());
    CHECK(registry.entries().empty());

    fs::remove_all(root, ec);
}
