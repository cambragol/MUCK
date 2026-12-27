#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>

#include "fission/FissionIds.h"
#include "fission/FissionProtoRegistry.h"
#include "resource/DataFileSystem.h"

namespace fs = std::filesystem;
using geck::Pro;
using geck::fission::FissionProtoRegistry;
using geck::fission::makeProtoPid;
using geck::resource::DataFileSystem;

namespace {

void writeFile(const fs::path& path, const std::string& contents)
{
    fs::create_directories(path.parent_path());
    std::ofstream stream(path, std::ios::binary);
    stream << contents;
}

fs::path testRoot(const char* name)
{
    return fs::path(GECK_TEST_TMP_DIR) / name;
}

} // namespace

TEST_CASE("FISSION proto registry resolves PIDs through named mod lists", "[fission][proto][registry]")
{
    const fs::path root = testRoot("fission_proto_registry_basic");
    std::error_code ec;
    fs::remove_all(root, ec);

    writeFile(root / "proto/items/items_ExampleMod.lst",
        "# full-line comment\r\n"
        "; another comment\n"
        "\r\n"
        "plasma_rifle.pro fid=6770 inventory_fid=42 ai=17 script=8 male_fid=101 female_fid=202\n"
        "fallback_blade\n"
        "missing_proto.pro\n");
    writeFile(root / "proto/items/plasma_rifle.pro", "fixture");
    writeFile(root / "proto/items/fallback_blade.pro", "fixture");

    DataFileSystem files;
    files.addDataPath(root);

    FissionProtoRegistry registry;
    const auto report = registry.rebuild(files);

    CHECK(report.listFilesScanned == 1);
    CHECK(report.entriesLoaded == 2);
    CHECK(report.missingProtoFiles == 1);
    CHECK(report.unreadableListFiles == 0);
    CHECK(report.collisions.empty());
    REQUIRE(registry.entries().size() == 2);

    const uint32_t pid = makeProtoPid(
        "ExampleMod", "plasma_rifle", Pro::OBJECT_TYPE::ITEM);
    const auto* entry = registry.findByPid(pid);
    REQUIRE(entry != nullptr);
    CHECK(entry->pid == pid);
    CHECK(entry->type == Pro::OBJECT_TYPE::ITEM);
    CHECK(entry->modName == "ExampleMod");
    CHECK(entry->protoName == "plasma_rifle");
    CHECK(entry->listPath == fs::path("proto/items/items_ExampleMod.lst"));
    CHECK(entry->protoPath == fs::path("proto/items/plasma_rifle.pro"));
    CHECK(entry->messageOffset == 0);

    REQUIRE(entry->overrides.fid.has_value());
    CHECK(*entry->overrides.fid == 6770);
    REQUIRE(entry->overrides.inventoryFid.has_value());
    CHECK(*entry->overrides.inventoryFid == 42);
    REQUIRE(entry->overrides.aiPacket.has_value());
    CHECK(*entry->overrides.aiPacket == 17);
    REQUIRE(entry->overrides.script.has_value());
    CHECK(*entry->overrides.script == 8);
    REQUIRE(entry->overrides.maleFid.has_value());
    CHECK(*entry->overrides.maleFid == 101);
    REQUIRE(entry->overrides.femaleFid.has_value());
    CHECK(*entry->overrides.femaleFid == 202);

    const auto* byName = registry.findByName(
        "examplemod", "PLASMA_RIFLE", Pro::OBJECT_TYPE::ITEM);
    REQUIRE(byName != nullptr);
    CHECK(byName->pid == pid);

    const auto* second = registry.findByPid(makeProtoPid(
        "ExampleMod", "fallback_blade", Pro::OBJECT_TYPE::ITEM));
    REQUIRE(second != nullptr);
    CHECK(second->messageOffset == 1);

    CHECK(registry.findByPid(0x00000001) == nullptr);

    fs::remove_all(root, ec);
}

TEST_CASE("FISSION proto registry scans all six prototype categories", "[fission][proto][registry]")
{
    const fs::path root = testRoot("fission_proto_registry_types");
    std::error_code ec;
    fs::remove_all(root, ec);

    struct TypeFixture {
        const char* directory;
        const char* listPrefix;
        const char* protoName;
        Pro::OBJECT_TYPE type;
    };
    const TypeFixture types[] = {
        { "items", "items", "new_item", Pro::OBJECT_TYPE::ITEM },
        { "critters", "critters", "new_critter", Pro::OBJECT_TYPE::CRITTER },
        { "scenery", "scenery", "new_scenery", Pro::OBJECT_TYPE::SCENERY },
        { "walls", "walls", "new_wall", Pro::OBJECT_TYPE::WALL },
        { "tiles", "tiles", "new_tile", Pro::OBJECT_TYPE::TILE },
        { "misc", "misc", "new_misc", Pro::OBJECT_TYPE::MISC },
    };

    for (const auto& type : types) {
        const fs::path directory = root / "proto" / type.directory;
        writeFile(directory / (std::string(type.listPrefix) + "_testmod.lst"),
            std::string(type.protoName) + "\n");
        writeFile(directory / (std::string(type.protoName) + ".pro"), "fixture");
    }

    DataFileSystem files;
    files.addDataPath(root);

    FissionProtoRegistry registry;
    const auto report = registry.rebuild(files);

    CHECK(report.listFilesScanned == 6);
    CHECK(report.entriesLoaded == 6);
    REQUIRE(registry.entries().size() == 6);

    for (const auto& type : types) {
        const auto* entry = registry.findByPid(makeProtoPid(
            "testmod", type.protoName, type.type));
        REQUIRE(entry != nullptr);
        CHECK(entry->type == type.type);
        CHECK(entry->protoName == type.protoName);
    }

    fs::remove_all(root, ec);
}

TEST_CASE("FISSION proto registry reports PID collisions and preserves FISSION message offsets", "[fission][proto][registry]")
{
    const fs::path root = testRoot("fission_proto_registry_collisions");
    std::error_code ec;
    fs::remove_all(root, ec);

    writeFile(root / "proto/items/items_collisionmod.lst",
        "first_item.pro\n"
        "first_item.pro fid=99\n"
        "missing_item.pro\n"
        "second_item.pro\n");
    writeFile(root / "proto/items/first_item.pro", "fixture");
    writeFile(root / "proto/items/second_item.pro", "fixture");

    DataFileSystem files;
    files.addDataPath(root);

    FissionProtoRegistry registry;
    const auto report = registry.rebuild(files);

    CHECK(report.entriesLoaded == 2);
    CHECK(report.missingProtoFiles == 1);
    REQUIRE(report.collisions.size() == 1);
    CHECK(report.collisions[0].pid == makeProtoPid(
        "collisionmod", "first_item", Pro::OBJECT_TYPE::ITEM));
    CHECK(report.collisions[0].existingModName == "collisionmod");
    CHECK(report.collisions[0].rejectedModName == "collisionmod");

    const auto* first = registry.findByPid(makeProtoPid(
        "collisionmod", "first_item", Pro::OBJECT_TYPE::ITEM));
    const auto* second = registry.findByPid(makeProtoPid(
        "collisionmod", "second_item", Pro::OBJECT_TYPE::ITEM));
    REQUIRE(first != nullptr);
    REQUIRE(second != nullptr);
    CHECK(first->messageOffset == 0);
    CHECK(second->messageOffset == 1);
    CHECK(registry.findByName(
        "collisionmod", "not_loaded", Pro::OBJECT_TYPE::ITEM) == nullptr);

    fs::remove_all(root, ec);
}

TEST_CASE("FISSION proto registry orders list filenames case-insensitively within one mount", "[fission][proto][registry]")
{
    const fs::path root = testRoot("fission_proto_registry_order");
    std::error_code ec;
    fs::remove_all(root, ec);

    writeFile(root / "proto/items/items_zeta.lst", "zeta_item\n");
    writeFile(root / "proto/items/zeta_item.pro", "fixture");
    writeFile(root / "proto/items/items_Alpha.lst", "alpha_item\n");
    writeFile(root / "proto/items/alpha_item.pro", "fixture");

    DataFileSystem files;
    files.addDataPath(root);

    FissionProtoRegistry registry;
    const auto report = registry.rebuild(files);

    CHECK(report.entriesLoaded == 2);
    REQUIRE(registry.entries().size() == 2);
    CHECK(registry.entries()[0].modName == "Alpha");
    CHECK(registry.entries()[1].modName == "zeta");

    fs::remove_all(root, ec);
}

TEST_CASE("FISSION proto registry rebuild replaces its previous index", "[fission][proto][registry]")
{
    const fs::path root = testRoot("fission_proto_registry_rebuild");
    std::error_code ec;
    fs::remove_all(root, ec);

    writeFile(root / "proto/items/items_testmod.lst", "old_item\n");
    writeFile(root / "proto/items/old_item.pro", "fixture");

    DataFileSystem files;
    files.addDataPath(root);

    FissionProtoRegistry registry;
    REQUIRE(registry.rebuild(files).entriesLoaded == 1);
    REQUIRE(registry.findByPid(makeProtoPid(
        "testmod", "old_item", Pro::OBJECT_TYPE::ITEM)) != nullptr);

    // The mounted native VFS is a snapshot; clear and remount after changing test data.
    files.clear();
    fs::remove(root / "proto/items/old_item.pro", ec);
    fs::remove(root / "proto/items/items_testmod.lst", ec);
    files.addDataPath(root);

    const auto report = registry.rebuild(files);
    CHECK(report.entriesLoaded == 0);
    CHECK(registry.entries().empty());
    CHECK(registry.findByPid(makeProtoPid(
        "testmod", "old_item", Pro::OBJECT_TYPE::ITEM)) == nullptr);

    fs::remove_all(root, ec);
}

TEST_CASE("FISSION prototype PID collisions follow mounted-source order", "[fission][proto][registry][mount-order]")
{
    const fs::path root = testRoot("fission_proto_registry_mount_order");
    const fs::path lowerPriority = root / "lower";
    const fs::path higherPriority = root / "higher";
    std::error_code ec;
    fs::remove_all(root, ec);

    constexpr const char* lowerMod = "M7346x6ha";
    constexpr const char* lowerProto = "Pq6mxmztw";
    constexpr const char* higherMod = "M1ab037ib";
    constexpr const char* higherProto = "Pe25v7zno";
    const uint32_t sharedPid = makeProtoPid(lowerMod, lowerProto, Pro::OBJECT_TYPE::ITEM);
    REQUIRE(sharedPid == makeProtoPid(higherMod, higherProto, Pro::OBJECT_TYPE::ITEM));

    // The higher-priority mod filename sorts first alphabetically. It must not
    // displace the first mounted definition when the two distinct identities collide.
    writeFile(lowerPriority / "data/proto/items/items_M7346x6ha.lst", "Pq6mxmztw.pro\n");
    writeFile(lowerPriority / "data/proto/items/Pq6mxmztw.pro", "fixture");
    writeFile(higherPriority / "proto/items/items_M1ab037ib.lst", "Pe25v7zno.pro\n");
    writeFile(higherPriority / "proto/items/Pe25v7zno.pro", "fixture");

    {
        DataFileSystem files;
        files.addDataPath(lowerPriority);
        files.addDataPath(higherPriority);

        FissionProtoRegistry registry;
        const auto report = registry.rebuild(files);
        CHECK(report.entriesLoaded == 1);
        REQUIRE(report.collisions.size() == 1);
        CHECK(report.collisions.front().existingModName == lowerMod);
        CHECK(report.collisions.front().rejectedModName == higherMod);
        const auto* winner = registry.findByPid(sharedPid);
        REQUIRE(winner != nullptr);
        CHECK(winner->modName == lowerMod);
        CHECK(winner->protoName == lowerProto);
    }

    {
        DataFileSystem files;
        files.addDataPath(higherPriority);
        files.addDataPath(lowerPriority);

        FissionProtoRegistry registry;
        const auto report = registry.rebuild(files);
        CHECK(report.entriesLoaded == 1);
        REQUIRE(report.collisions.size() == 1);
        CHECK(report.collisions.front().existingModName == higherMod);
        CHECK(report.collisions.front().rejectedModName == lowerMod);
        const auto* winner = registry.findByPid(sharedPid);
        REQUIRE(winner != nullptr);
        CHECK(winner->modName == higherMod);
        CHECK(winner->protoName == higherProto);
    }

    fs::remove_all(root, ec);
}
