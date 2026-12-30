#include <catch2/catch_test_macros.hpp>

#include "resource/ExternalResourceSourceManager.h"
#include "resource/GameResources.h"
#include "support/Fixtures.h"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>
#include <vector>

namespace fs = std::filesystem;
using geck::resource::ExternalResourceSourceLayout;
using geck::resource::ExternalResourceSourceManager;

#ifndef GECK_TEST_TMP_DIR
#error "GECK_TEST_TMP_DIR must be defined for this test target (see tests/CMakeLists.txt)"
#endif

namespace {

struct TempDir {
    fs::path root;

    explicit TempDir(const char* name)
    {
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        root = fs::path(GECK_TEST_TMP_DIR) / (std::string(name) + "_" + std::to_string(stamp));
        fs::create_directories(root);
    }

    ~TempDir()
    {
        std::error_code ec;
        fs::remove_all(root, ec);
    }

    TempDir(const TempDir&) = delete;
    TempDir& operator=(const TempDir&) = delete;
};

void touch(const fs::path& path)
{
    fs::create_directories(path.parent_path());
    std::ofstream output(path, std::ios::binary | std::ios::trunc);
    REQUIRE(output.is_open());
    output << "fixture";
    REQUIRE(output.good());
}

std::vector<fs::path> names(const ExternalResourceSourceLayout& layout)
{
    std::vector<fs::path> result;
    result.reserve(layout.layers.size());
    for (const auto& layer : layout.layers) {
        result.push_back(layer.lexically_relative(layout.rootPath));
    }
    return result;
}

} // namespace

TEST_CASE("External source groups all game archives and loose layers in game priority order", "[resource][external-source]")
{
    TempDir temp("external_source_game_layout");
    const fs::path root = temp.root / "Sonora";
    for (const char* name : { "master", "critter", "data", "mods/foc" }) {
        fs::create_directories(root / name);
    }
    for (const char* name : { "master.dat", "critter.dat", "f2_res.dat", "ce.dat",
             "patch001.dat", "patch000.dat", "patch_old.dat", "sonora.dat" }) {
        touch(root / name);
    }
    touch(root / "mods/one.dat");
    touch(root / "mods/two.dat");
    fs::create_directories(root / "mods/loose_mod/data");
    touch(root / "mods/mod_Sonora.dat");
    touch(root / "mods/mod_Disabled.dat");
    touch(root / "mods/unlisted.dat");
    {
        std::ofstream order(root / "mods/mods_order.txt", std::ios::binary | std::ios::trunc);
        order << "two.dat\n"
              << "enabled|Sonora\n"
              << "disabled|Disabled\n"
              << "loose_mod\n"
              << "one.dat\n";
    }

    std::string error;
    const auto layout = geck::resource::resolveExternalResourceSourceLayout(root, &error);
    REQUIRE(layout.has_value());
    CHECK(error.empty());
    CHECK(layout->rootPath == fs::weakly_canonical(root));
    CHECK(names(*layout) == std::vector<fs::path>{
        "master.dat", "master", "critter.dat", "critter", "patch000.dat", "patch001.dat",
        "ce.dat", "f2_res.dat", "patch_old.dat", "sonora.dat", fs::path("mods/two.dat"),
        fs::path("mods/mod_Sonora.dat"), fs::path("mods/loose_mod"), fs::path("mods/one.dat"),
        "data", fs::path("mods/foc")
    });
}

TEST_CASE("External source discovers mod archives lexically when no order file exists", "[resource][external-source]")
{
    TempDir temp("external_source_discovered_mods");
    const fs::path root = temp.root / "Fallout 2";
    touch(root / "master.dat");
    touch(root / "mods/zeta.dat");
    touch(root / "mods/alpha.dat");
    fs::create_directories(root / "mods/foc");

    std::string error;
    const auto layout = geck::resource::resolveExternalResourceSourceLayout(root, &error);
    REQUIRE(layout.has_value());
    CHECK(names(*layout) == std::vector<fs::path>{
        "master.dat", fs::path("mods/alpha.dat"), fs::path("mods/zeta.dat"), ".", fs::path("mods/foc")
    });
}

TEST_CASE("Selecting any standard game layer resolves the same external source", "[resource][external-source]")
{
    TempDir temp("external_source_selection");
    const fs::path root = temp.root / "Fallout 2";
    fs::create_directories(root / "data/proto/items");
    touch(root / "master.dat");
    touch(root / "critter.dat");
    touch(root / "patch000.dat");
    touch(root / "data/proto/items/items.lst");

    std::string error;
    const auto fromRoot = geck::resource::resolveExternalResourceSourceLayout(root, &error);
    const auto fromMaster = geck::resource::resolveExternalResourceSourceLayout(root / "master.dat", &error);
    const auto fromCritter = geck::resource::resolveExternalResourceSourceLayout(root / "critter.dat", &error);
    const auto fromPatch = geck::resource::resolveExternalResourceSourceLayout(root / "patch000.dat", &error);
    const auto fromData = geck::resource::resolveExternalResourceSourceLayout(root / "data", &error);

    REQUIRE(fromRoot.has_value());
    REQUIRE(fromMaster.has_value());
    REQUIRE(fromCritter.has_value());
    REQUIRE(fromPatch.has_value());
    REQUIRE(fromData.has_value());
    CHECK(fromMaster->rootPath == fromRoot->rootPath);
    CHECK(fromCritter->rootPath == fromRoot->rootPath);
    CHECK(fromPatch->rootPath == fromRoot->rootPath);
    CHECK(fromData->rootPath == fromRoot->rootPath);
    CHECK(fromMaster->layers == fromRoot->layers);
    CHECK(fromCritter->layers == fromRoot->layers);
    CHECK(fromPatch->layers == fromRoot->layers);
    CHECK(fromData->layers == fromRoot->layers);
}

TEST_CASE("External source supports extracted master critter and data directories", "[resource][external-source]")
{
    TempDir temp("external_source_extracted_layout");
    const fs::path root = temp.root / "Extracted Sonora";
    for (const char* name : { "master", "critter", "data" }) {
        fs::create_directories(root / name);
    }
    touch(root / "master/proto/items/items.lst");
    touch(root / "critter/art/critters/00000001.frm");

    std::string error;
    const auto fromRoot = geck::resource::resolveExternalResourceSourceLayout(root, &error);
    const auto fromMaster = geck::resource::resolveExternalResourceSourceLayout(root / "master", &error);
    const auto fromCritter = geck::resource::resolveExternalResourceSourceLayout(root / "critter", &error);
    const auto fromData = geck::resource::resolveExternalResourceSourceLayout(root / "data", &error);

    REQUIRE(fromRoot.has_value());
    REQUIRE(fromMaster.has_value());
    REQUIRE(fromCritter.has_value());
    REQUIRE(fromData.has_value());
    CHECK(fromMaster->rootPath == fromRoot->rootPath);
    CHECK(fromCritter->rootPath == fromRoot->rootPath);
    CHECK(fromData->rootPath == fromRoot->rootPath);
    CHECK(fromMaster->layers == fromRoot->layers);
    CHECK(fromCritter->layers == fromRoot->layers);
    CHECK(fromData->layers == fromRoot->layers);
    CHECK(names(*fromRoot) == std::vector<fs::path>{ "master", "critter", "data" });
}

TEST_CASE("External source treats extracted master.dat and critter.dat folders as game layers", "[resource][external-source]")
{
    TempDir temp("external_source_archive_named_directories");
    const fs::path root = temp.root / "Sonora";
    touch(root / "master.dat/proto/items/items.lst");
    touch(root / "critter.dat/art/critters/00000001.frm");
    touch(root / "data/maps/worldmap.txt");

    std::string error;
    const auto fromRoot = geck::resource::resolveExternalResourceSourceLayout(root, &error);
    const auto fromMasterDirectory = geck::resource::resolveExternalResourceSourceLayout(root / "master.dat", &error);
    const auto fromCritterDirectory = geck::resource::resolveExternalResourceSourceLayout(root / "critter.dat", &error);

    REQUIRE(fromRoot.has_value());
    REQUIRE(fromMasterDirectory.has_value());
    REQUIRE(fromCritterDirectory.has_value());
    CHECK(error.empty());
    CHECK(fromRoot->rootPath == fs::weakly_canonical(root));
    CHECK(fromMasterDirectory->rootPath == fromRoot->rootPath);
    CHECK(fromCritterDirectory->rootPath == fromRoot->rootPath);
    CHECK(names(*fromRoot) == std::vector<fs::path>{ "master.dat", "critter.dat", "data" });
    CHECK(fromMasterDirectory->layers == fromRoot->layers);
    CHECK(fromCritterDirectory->layers == fromRoot->layers);

    ExternalResourceSourceManager manager;
    const auto source = manager.mount(root / "master.dat", "source-sonora-folder", "Sonora", &error);
    REQUIRE(source.has_value());
    CHECK(error.empty());
    REQUIRE(source->resources != nullptr);
    const auto files = source->resources->files().list();
    CHECK(files.size() == 3);
    CHECK(source->resources->files().exists("proto/items/items.lst"));
    CHECK(source->resources->files().exists("art/critters/00000001.frm"));
    CHECK(source->resources->files().exists("maps/worldmap.txt"));
}

TEST_CASE("Selecting a DAT inside a named layer resolves its sibling game folders", "[resource][external-source]")
{
    TempDir temp("external_source_nested_layer_archive");
    const fs::path root = temp.root / "Sonora";
    touch(root / "master/master.dat");
    touch(root / "critter/critter.dat");
    touch(root / "data/proto/items/items.lst");
    touch(root / "master/proto/items/items.lst");

    std::string error;
    const auto fromMasterArchive = geck::resource::resolveExternalResourceSourceLayout(
        root / "master/master.dat", &error);
    REQUIRE(fromMasterArchive.has_value());
    CHECK(error.empty());
    CHECK(fromMasterArchive->rootPath == fs::weakly_canonical(root));
    CHECK(names(*fromMasterArchive) == std::vector<fs::path>{
        fs::path("master/master.dat"), fs::path("master"),
        fs::path("critter/critter.dat"), fs::path("critter"), fs::path("data")
    });

    const auto fromCritterArchive = geck::resource::resolveExternalResourceSourceLayout(
        root / "critter/critter.dat", &error);
    REQUIRE(fromCritterArchive.has_value());
    CHECK(fromCritterArchive->rootPath == fromMasterArchive->rootPath);
    CHECK(fromCritterArchive->layers == fromMasterArchive->layers);
}

TEST_CASE("Mounting a nested game DAT indexes its archive files and sibling loose folders", "[resource][external-source]")
{
    TempDir temp("external_source_nested_archive_contents");
    const fs::path root = temp.root / "Sonora";
    fs::create_directories(root / "master");
    fs::create_directories(root / "critter/art/critters");
    fs::create_directories(root / "data/proto/items");
    std::error_code ec;
    fs::copy_file(geck::test::dataPath("f2_res.dat"), root / "master/master.dat",
        fs::copy_options::overwrite_existing, ec);
    REQUIRE_FALSE(ec);
    touch(root / "critter/art/critters/00000001.frm");
    touch(root / "data/proto/items/items.lst");

    ExternalResourceSourceManager manager;
    std::string error;
    const auto source = manager.mount(root / "master/master.dat", "source-sonora", "Sonora", &error);
    REQUIRE(source.has_value());
    CHECK(error.empty());
    REQUIRE(source->resources != nullptr);

    const auto files = source->resources->files().list();
    CHECK(files.size() >= 180);
    CHECK(source->resources->files().exists("art/intrface/hr_alltlk.frm"));
    CHECK(source->resources->files().exists("art/critters/00000001.frm"));
    CHECK(source->resources->files().exists("proto/items/items.lst"));
}

TEST_CASE("Selecting a conversion DAT groups its sibling loose data layer", "[resource][external-source]")
{
    TempDir temp("external_source_conversion_dat");
    const fs::path root = temp.root / "Sonora Conversion";
    touch(root / "sonora.dat");
    touch(root / "data/proto/items/items.lst");

    std::string error;
    const auto fromArchive = geck::resource::resolveExternalResourceSourceLayout(root / "sonora.dat", &error);
    REQUIRE(fromArchive.has_value());
    CHECK(fromArchive->rootPath == fs::weakly_canonical(root));
    CHECK(names(*fromArchive) == std::vector<fs::path>{ "sonora.dat", "data" });
}

TEST_CASE("A standalone DAT remains an independent external source", "[resource][external-source]")
{
    TempDir temp("external_source_standalone_dat");
    const fs::path archive = temp.root / "custom_archive.dat";
    touch(archive);

    std::string error;
    const auto layout = geck::resource::resolveExternalResourceSourceLayout(archive, &error);
    REQUIRE(layout.has_value());
    CHECK(layout->rootPath == fs::weakly_canonical(archive));
    REQUIRE(layout->layers.size() == 1);
    CHECK(layout->layers.front() == fs::weakly_canonical(archive));
}

TEST_CASE("External source manager reads from its private source without changing target resources", "[resource][external-source]")
{
    TempDir temp("external_source_private_mount");
    const fs::path targetRoot = temp.root / "target";
    const fs::path externalRoot = temp.root / "Sonora";
    fs::create_directories(targetRoot);
    touch(externalRoot / "proto/items/items.lst");
    {
        std::ofstream output(externalRoot / "proto/items/items.lst", std::ios::binary | std::ios::trunc);
        output << "sonora_item.pro\r\n";
    }

    geck::resource::GameResources target;
    target.files().addDataPath(targetRoot);

    ExternalResourceSourceManager manager;
    std::string error;
    const auto source = manager.mount(externalRoot, "source-sonora", "Sonora", &error);
    REQUIRE(source.has_value());
    CHECK(error.empty());
    CHECK(source->resources != nullptr);
    CHECK(source->id == "source-sonora");
    CHECK(source->name == "Sonora");
    CHECK_FALSE(target.files().exists("proto/items/items.lst"));

    const auto bytes = manager.readRawBytes(source->id, "proto/items/items.lst");
    REQUIRE(bytes.has_value());
    CHECK(std::string(bytes->begin(), bytes->end()) == "sonora_item.pro\r\n");

    const fs::path secondRoot = temp.root / "Restoration";
    fs::create_directories(secondRoot / "proto/items");
    {
        std::ofstream output(secondRoot / "proto/items/items.lst", std::ios::binary | std::ios::trunc);
        output << "restoration_item.pro\r\n";
    }
    const auto second = manager.mount(secondRoot, "source-restoration", "Restoration", &error);
    REQUIRE(second.has_value());
    const auto secondBytes = manager.readRawBytes(second->id, "proto/items/items.lst");
    REQUIRE(secondBytes.has_value());
    CHECK(std::string(secondBytes->begin(), secondBytes->end()) == "restoration_item.pro\r\n");
    CHECK(manager.resources(source->id) != manager.resources(second->id));
    CHECK_FALSE(target.files().exists("proto/items/items.lst"));

    CHECK(manager.resources(source->id) == source->resources);
    CHECK(manager.unmount(source->id));
    CHECK(manager.resources(source->id) == nullptr);
}

TEST_CASE("An external game source exposes prototype and critter artwork from different layers", "[resource][external-source]")
{
    TempDir temp("external_source_critter_layers");
    const fs::path root = temp.root / "Sonora";
    touch(root / "master/proto/critters/00000001.pro");
    touch(root / "critter/art/critters/00000001.frm");
    touch(root / "data/proto/items/items.lst");

    ExternalResourceSourceManager manager;
    std::string error;
    const auto source = manager.mount(root, "source-sonora", "Sonora", &error);
    REQUIRE(source.has_value());
    REQUIRE(source->layers.size() == 3);

    const auto prototype = manager.readRawBytes(source->id, "proto/critters/00000001.pro");
    const auto artwork = manager.readRawBytes(source->id, "art/critters/00000001.frm");
    const auto itemList = manager.readRawBytes(source->id, "proto/items/items.lst");
    REQUIRE(prototype.has_value());
    REQUIRE(artwork.has_value());
    REQUIRE(itemList.has_value());
}
