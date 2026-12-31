#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>
#include <vector>

#include "fission/FissionIds.h"
#include "fission/FissionProtoLoader.h"
#include "fission/FissionProtoRegistry.h"
#include "format/pro/Pro.h"
#include "format/map/MapScript.h"
#include "resource/DataFileSystem.h"
#include "writer/pro/ProWriter.h"

namespace fs = std::filesystem;
using geck::Pro;
using geck::ProWriter;
using geck::fission::FissionProtoLoadOptions;
using geck::fission::FissionProtoRegistry;
using geck::fission::loadFissionProto;
using geck::fission::makeMessageBlockBaseId;
using geck::fission::makeProtoPid;
using geck::fission::MessageBlockType;
using geck::resource::DataFileSystem;

namespace {

fs::path testRoot(const char* name)
{
    return fs::path(GECK_TEST_TMP_DIR) / name;
}

void writeText(const fs::path& path, const std::string& contents)
{
    fs::create_directories(path.parent_path());
    std::ofstream stream(path, std::ios::binary);
    REQUIRE(stream.is_open());
    stream << contents;
    REQUIRE(stream.good());
}

void writePro(const Pro& proto, const fs::path& path)
{
    ProWriter writer;
    writer.openFile(path);
    REQUIRE(writer.write(proto));
}

} // namespace

TEST_CASE("FISSION loader reads a registered item and applies runtime identity and overrides", "[fission][proto][loader]")
{
    const fs::path root = testRoot("fission_proto_loader_item");
    std::error_code ec;
    fs::remove_all(root, ec);

    const fs::path protoPath = root / "proto/items/armor_item.pro";
    Pro source(protoPath);
    source.header.PID = static_cast<int32_t>(Pro::makePid(Pro::OBJECT_TYPE::ITEM, 1));
    source.header.message_id = 1234;
    source.header.FID = 0x00010042;
    source.commonItemData.flagsExt = 0x11223344;
    source.commonItemData.SID = 31;
    source.commonItemData.materialId = 5;
    source.commonItemData.weight = 77;
    source.commonItemData.inventoryFID = 42;
    source.setObjectSubtypeId(static_cast<unsigned int>(Pro::ITEM_TYPE::ARMOR));
    source.armorData.armorClass = 9;
    source.armorData.armorMaleFID = 55;
    source.armorData.armorFemaleFID = 66;
    writePro(source, protoPath);

    // A preceding valid list entry reserves one name/description pair.
    writeText(root / "proto/items/items_ExampleMod.lst",
        "first_item\n"
        "armor_item fid=4200 inventory_fid=4201 script=8 male_fid=101 female_fid=202\n");
    writeText(root / "proto/items/first_item.pro", "registry existence fixture");

    {
        DataFileSystem files;
        files.addDataPath(root);

        FissionProtoRegistry registry;
        const auto report = registry.rebuild(files);
        REQUIRE(report.entriesLoaded == 2);

        const auto* entry = registry.findByPid(
            makeProtoPid("ExampleMod", "armor_item", Pro::OBJECT_TYPE::ITEM));
        REQUIRE(entry != nullptr);
        CHECK(entry->messageOffset == 1);

        auto loaded = loadFissionProto(*entry, files);
        REQUIRE(loaded != nullptr);

        CHECK(loaded->type() == Pro::OBJECT_TYPE::ITEM);
        CHECK(loaded->itemType() == Pro::ITEM_TYPE::ARMOR);
        CHECK(static_cast<uint32_t>(loaded->header.PID) == entry->pid);
        CHECK(loaded->header.message_id == makeMessageBlockBaseId(
            MessageBlockType::PROTO, "ExampleMod", "item") + 2u);
        CHECK(static_cast<uint32_t>(loaded->header.FID) == 0x80010068u);
        CHECK(static_cast<uint32_t>(loaded->commonItemData.inventoryFID) == 0x87000069u);
        CHECK(loaded->commonItemData.SID == 7u);
        CHECK(loaded->armorData.armorMaleFID == 101);
        CHECK(loaded->armorData.armorFemaleFID == 202);

        // Fields without list overrides continue to come from the .pro file.
        CHECK(loaded->commonItemData.flagsExt == 0x11223344u);
        CHECK(loaded->commonItemData.materialId == 5u);
        CHECK(loaded->commonItemData.weight == 77u);
        CHECK(loaded->armorData.armorClass == 9u);
    }

    fs::remove_all(root, ec);
}

TEST_CASE("FISSION loader applies critter AI and script overrides and uses art availability for death FIDs", "[fission][proto][loader]")
{
    const fs::path root = testRoot("fission_proto_loader_critter");
    std::error_code ec;
    fs::remove_all(root, ec);

    const fs::path protoPath = root / "proto/critters/new_critter.pro";
    Pro source(protoPath);
    source.header.PID = static_cast<int32_t>(Pro::makePid(Pro::OBJECT_TYPE::CRITTER, 1));
    source.header.message_id = 4321;
    source.header.FID = static_cast<int32_t>(
        0x01000000u | 0x20000000u | 0x00140000u | 0x00002000u | 0x14u);
    source.commonItemData.SID = 19;
    source.critterData.aiPacket = 13;
    source.critterData.teamNumber = 7;
    source.critterData.maxHitPoints = 45;
    writePro(source, protoPath);

    writeText(root / "proto/critters/critters_TestMod.lst",
        "new_critter fid=4500 ai=77 script=3\n");

    {
        DataFileSystem files;
        files.addDataPath(root);

        FissionProtoRegistry registry;
        REQUIRE(registry.rebuild(files).entriesLoaded == 1);
        const auto* entry = registry.findByPid(
            makeProtoPid("TestMod", "new_critter", Pro::OBJECT_TYPE::CRITTER));
        REQUIRE(entry != nullptr);

        std::vector<uint32_t> checkedFids;
        FissionProtoLoadOptions options;
        options.artExists = [&checkedFids](uint32_t fid) {
            checkedFids.push_back(fid);
            return ((fid & 0x70000000u) >> 28) == 1u;
        };

        auto loaded = loadFissionProto(*entry, files, options);
        REQUIRE(loaded != nullptr);
        CHECK(loaded->type() == Pro::OBJECT_TYPE::CRITTER);
        CHECK(static_cast<uint32_t>(loaded->header.PID) == entry->pid);
        CHECK(loaded->critterData.aiPacket == 77u);
        CHECK(loaded->commonItemData.SID == 2u);
        CHECK(static_cast<uint32_t>(loaded->header.FID) == 0x91142194u);
        REQUIRE(checkedFids.size() == 2);
        CHECK(((checkedFids[0] & 0x70000000u) >> 28) == 2u);
        CHECK(((checkedFids[1] & 0x70000000u) >> 28) == 1u);
        CHECK(loaded->critterData.teamNumber == 7u);
        CHECK(loaded->critterData.maxHitPoints == 45u);

        // FISSION needs artExists for this conditional rotation fallback. The
        // loader refuses to guess when the caller cannot supply that resource check.
        CHECK_THROWS(loadFissionProto(*entry, files));
    }

    fs::remove_all(root, ec);
}

TEST_CASE("FISSION tile script override is applied to the tile SID field", "[fission][proto][loader]")
{
    const fs::path root = testRoot("fission_proto_loader_tile");
    std::error_code ec;
    fs::remove_all(root, ec);

    const fs::path protoPath = root / "proto/tiles/new_floor.pro";
    Pro source(protoPath);
    source.header.PID = static_cast<int32_t>(Pro::makePid(Pro::OBJECT_TYPE::TILE, 1));
    source.header.message_id = 123;
    source.header.FID = 0x04000001;
    // In a TILE PRO these three words occupy the generic header's corresponding
    // slots: flags, extendedFlags and SID. The final word is tile materialId.
    source.header.light_distance = 0x11;
    source.header.light_intensity = 0x22;
    source.header.flags = 0x33;
    source.tileData.materialId = 0x44;
    writePro(source, protoPath);

    writeText(root / "proto/tiles/tiles_TestMod.lst", "new_floor script=12\n");

    {
        DataFileSystem files;
        files.addDataPath(root);

        FissionProtoRegistry registry;
        REQUIRE(registry.rebuild(files).entriesLoaded == 1);
        const auto* entry = registry.findByPid(
            makeProtoPid("TestMod", "new_floor", Pro::OBJECT_TYPE::TILE));
        REQUIRE(entry != nullptr);

        auto loaded = loadFissionProto(*entry, files);
        REQUIRE(loaded != nullptr);
        CHECK(loaded->type() == Pro::OBJECT_TYPE::TILE);
        CHECK(loaded->header.light_distance == 0x11u);
        CHECK(loaded->header.light_intensity == 0x22u);
        CHECK(loaded->header.flags == 11u);
        CHECK(loaded->tileData.materialId == 0x44u);
    }

    fs::remove_all(root, ec);
}

TEST_CASE("FISSION PRO script index accepts packed SIDs and normalized proto-list overrides", "[fission][proto][loader]")
{
    const uint32_t packedSid = geck::MapScript::makeSid(geck::MapScript::ScriptType::ITEM, 20);
    CHECK(packedSid == 0x03000014u);
    CHECK(geck::MapScript::sidIndex(packedSid) == 20u);

    // FissionProtoLoader converts an explicit proto-list script override to a
    // plain zero-based script index before it reaches the adoption workflow.
    CHECK(geck::MapScript::sidIndex(20u) == 20u);
}
