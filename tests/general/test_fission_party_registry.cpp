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

TEST_CASE("FISSION party registry keeps section zero out of vanilla PID collision checks", "[fission][party][registry][pid]")
{
    const fs::path root = testRoot("fission_party_pid_checks");
    std::error_code ec;
    fs::remove_all(root, ec);

    writeFile(root / "data/party.txt",
        "[Party Member 0]\nparty_member_pid=77\n"
        "[Party Member 1]\nparty_member_pid=100\n");
    writeFile(root / "data/party_alpha.txt",
        "[Party Member 0]\nparty_member_pid=100\n"
        "[Party Member 1]\nparty_member_pid=77\n");
    writeFile(root / "data/party_beta.txt",
        "[Party Member 0]\nparty_member_pid=77\n");

    DataFileSystem files;
    files.addDataPath(root);
    FissionPartyRegistry registry;
    const auto report = registry.rebuild(files);

    CHECK(report.modFilesScanned == 2);
    CHECK(report.modSectionsScanned == 3);
    CHECK(report.modEntriesLoaded == 1);
    CHECK(report.duplicatePidsRejected == 2);
    REQUIRE(report.collisions.size() == 2);
    CHECK(report.collisions[0].kind == FissionPartyMemberCollision::Kind::DuplicatePid);
    CHECK(report.collisions[0].rejectedModName == "alpha");
    CHECK(report.collisions[0].pid == 100);
    CHECK(report.collisions[1].rejectedModName == "beta");
    CHECK(report.collisions[1].pid == 77);

    // The mod's first section may reuse the vanilla dummy PID from section zero.
    const auto* allowed = registry.findByStableId(makePartyMemberStableId("alpha", "Party Member 1"));
    REQUIRE(allowed != nullptr);
    CHECK(allowed->pid == 77);
    CHECK(registry.findByPid(77) == allowed); // The accepted mod entry shadows only the dummy section-0 PID.

    fs::remove_all(root, ec);
}

TEST_CASE("FISSION party registry rejects stable-ID collisions in filename processing order", "[fission][party][registry][collision]")
{
    const fs::path root = testRoot("fission_party_stable_collision");
    std::error_code ec;
    fs::remove_all(root, ec);

    writeFile(root / "data/party.txt", "[Party Member 0]\nparty_member_pid=0\n");
    // These two (modName, section) pairs intentionally collide under FISSION's
    // normalized case-insensitive DJB2 key. m12... sorts before m145... with strcmp.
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
