#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <exception>
#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>

#include "fission/FissionIds.h"
#include "format/pro/Pro.h"
#include "resource/GameResources.h"
#include "writer/pro/ProWriter.h"

namespace fs = std::filesystem;
using geck::Pro;
using geck::ProWriter;
using geck::resource::GameResources;
using geck::fission::makeMessageBlockBaseId;
using geck::fission::makeProtoPid;
using geck::fission::MessageBlockType;

namespace {

fs::path testRoot()
{
    return fs::path(GECK_TEST_TMP_DIR) / "fission_unified_proto_resolution";
}

void writeText(const fs::path& path, const std::string& contents)
{
    fs::create_directories(path.parent_path());
    std::ofstream stream(path, std::ios::binary);
    REQUIRE(stream.is_open());
    stream << contents;
    REQUIRE(stream.good());
}

void writeItemProto(const fs::path& path, uint32_t storedPid, uint32_t messageId)
{
    Pro proto(path);
    proto.header.PID = static_cast<int32_t>(storedPid);
    proto.header.message_id = messageId;
    proto.header.FID = 0x00010042;
    proto.commonItemData.SID = 17;
    proto.commonItemData.materialId = 3;
    proto.setObjectSubtypeId(static_cast<unsigned int>(Pro::ITEM_TYPE::MISC));

    ProWriter writer;
    writer.openFile(path);
    REQUIRE(writer.write(proto));
}

} // namespace

TEST_CASE("GameResources resolves master and FISSION prototypes through one API", "[fission][proto][resolution]")
{
    const fs::path root = testRoot();
    std::error_code ec;
    fs::remove_all(root, ec);

    writeText(root / "proto/items/items.lst", "vanilla_item.pro\n");
    writeItemProto(root / "proto/items/vanilla_item.pro",
        Pro::makePid(Pro::OBJECT_TYPE::ITEM, 1), 111u);

    // The first valid mod-list entry reserves one name/description pair.
    writeText(root / "proto/items/items_examplemod.lst",
        "preceding_item\n"
        "fission_item\n");
    writeText(root / "proto/items/preceding_item.pro", "registry existence fixture");
    writeItemProto(root / "proto/items/fission_item.pro",
        Pro::makePid(Pro::OBJECT_TYPE::ITEM, 1), 222u);

    {
        GameResources resources;
        resources.files().addDataPath(root);

        // Master-game IDs continue to resolve through the original vanilla LST.
        const uint32_t masterPid = Pro::makePid(Pro::OBJECT_TYPE::ITEM, 1);
        CHECK(resources.protoPath(masterPid).filename().string() == "vanilla_item.pro");
        Pro* masterProto = resources.loadPro(masterPid);
        REQUIRE(masterProto != nullptr);
        CHECK(masterProto->path().filename().string() == "vanilla_item.pro");
        CHECK(static_cast<uint32_t>(masterProto->header.PID) == Pro::makePid(Pro::OBJECT_TYPE::ITEM, 1));
        CHECK(masterProto->header.message_id == 111u);

        // The same entry point recognises the reserved FISSION PID range and uses
        // the named registry plus FISSION's runtime overrides.
        const auto projectPrototypes = resources.fissionPrototypes("EXAMPLEMOD");
        REQUIRE(projectPrototypes.size() == 2);
        CHECK(projectPrototypes[0].protoName == "preceding_item");
        CHECK(projectPrototypes[1].protoName == "fission_item");
        CHECK(resources.fissionPrototypes("missing_mod").empty());

        const uint32_t modPid = makeProtoPid("examplemod", "fission_item", Pro::OBJECT_TYPE::ITEM);
        CHECK(resources.protoPath(modPid).filename().string() == "fission_item.pro");
        Pro* modProto = resources.loadPro(modPid);
        REQUIRE(modProto != nullptr);
        CHECK(modProto->path().filename().string() == "fission_item.pro");
        CHECK(static_cast<uint32_t>(modProto->header.PID) == modPid);
        CHECK(modProto->header.message_id == makeMessageBlockBaseId(
            MessageBlockType::PROTO, "examplemod", "item") + 2u);

        // Processed FISSION prototypes are cached separately from raw .pro files.
        CHECK(resources.loadPro(modPid) == modProto);
        Pro* rawProto = resources.repository().load<Pro>(resources.protoPath(modPid));
        REQUIRE(rawProto != nullptr);
        CHECK(rawProto != modProto);
        CHECK(static_cast<uint32_t>(rawProto->header.PID) == Pro::makePid(Pro::OBJECT_TYPE::ITEM, 1));
        CHECK(rawProto->header.message_id == 222u);
    }

    fs::remove_all(root, ec);
}

TEST_CASE("GameResources never treats an unknown FISSION PID as a vanilla LST index", "[fission][proto][resolution]")
{
    const fs::path root = testRoot();
    std::error_code ec;
    fs::remove_all(root, ec);
    writeText(root / "proto/items/items.lst", "vanilla_item.pro\n");
    writeItemProto(root / "proto/items/vanilla_item.pro",
        Pro::makePid(Pro::OBJECT_TYPE::ITEM, 1), 111u);

    {
        GameResources resources;
        resources.files().addDataPath(root);

        const uint32_t unknownPid = Pro::makePid(
            Pro::OBJECT_TYPE::ITEM, geck::fission::MOD_PROTO_START + 37u);
        std::string error;
        try {
            (void)resources.loadPro(unknownPid);
        } catch (const std::exception& exception) {
            error = exception.what();
        }

        CHECK(error.find("reserved mod range") != std::string::npos);
        CHECK(error.find("not present") != std::string::npos);
    }

    fs::remove_all(root, ec);
}

TEST_CASE("GameResources can rebuild the FISSION registry after mounting another mod layer", "[fission][proto][resolution]")
{
    const fs::path baseRoot = testRoot() / "base";
    const fs::path dependencyRoot = testRoot() / "dependency";
    std::error_code ec;
    fs::remove_all(testRoot(), ec);

    writeText(baseRoot / "proto/items/items_base_mod.lst", "base_item\n");
    writeItemProto(baseRoot / "proto/items/base_item.pro",
        Pro::makePid(Pro::OBJECT_TYPE::ITEM, 1), 111u);

    writeText(dependencyRoot / "proto/items/items_dependency.lst", "dependency_item\n");
    writeItemProto(dependencyRoot / "proto/items/dependency_item.pro",
        Pro::makePid(Pro::OBJECT_TYPE::ITEM, 1), 222u);

    {
        GameResources resources;
        resources.files().addDataPath(baseRoot);

        const uint32_t basePid = makeProtoPid("base_mod", "base_item", Pro::OBJECT_TYPE::ITEM);
        REQUIRE(resources.loadPro(basePid) != nullptr); // Builds the initial registry.

        resources.files().addDataPath(dependencyRoot);
        const uint32_t dependencyPid = makeProtoPid(
            "dependency", "dependency_item", Pro::OBJECT_TYPE::ITEM);

        // The registry is a snapshot; newly mounted dependencies become visible after rebuild.
        CHECK_THROWS(resources.loadPro(dependencyPid));
        const auto report = resources.rebuildFissionProtoRegistry();
        CHECK(report.entriesLoaded == 2);

        Pro* dependencyProto = resources.loadPro(dependencyPid);
        REQUIRE(dependencyProto != nullptr);
        CHECK(dependencyProto->path().filename().string() == "dependency_item.pro");
        CHECK(static_cast<uint32_t>(dependencyProto->header.PID) == dependencyPid);
    }

    fs::remove_all(testRoot(), ec);
}
