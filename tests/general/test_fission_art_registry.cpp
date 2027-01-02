#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>

#include "fission/FissionArtRegistry.h"
#include "fission/FissionIds.h"
#include "format/frm/Frm.h"
#include "resource/DataFileSystem.h"
#include "resource/GameResources.h"

namespace fs = std::filesystem;
using geck::Frm;
using geck::fission::ArtType;
using geck::fission::FissionArtRegistry;
using geck::fission::makeArtIndex;
using geck::resource::DataFileSystem;
using geck::resource::GameResources;

namespace {

void writeFile(const fs::path& path, const std::string& contents = {})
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

uint32_t extendedFid(Frm::FRM_TYPE type, int artIndex)
{
    REQUIRE(artIndex >= 4096);
    REQUIRE(artIndex < 8192);
    return 0x80000000u
        | (static_cast<uint32_t>(type) << 24)
        | static_cast<uint32_t>(artIndex - 4096);
}

} // namespace

TEST_CASE("FISSION art registry reads all art categories and retains FRM paths", "[fission][art][registry]")
{
    const fs::path root = testRoot("fission_art_registry_categories");
    std::error_code ec;
    fs::remove_all(root, ec);

    struct CategoryFixture {
        const char* directory;
        const char* prefix;
        ArtType type;
    };
    constexpr std::array<CategoryFixture, 11> categories = {{
        {"items", "items", ArtType::ITEM},
        {"critters", "critters", ArtType::CRITTER},
        {"scenery", "scenery", ArtType::SCENERY},
        {"walls", "walls", ArtType::WALL},
        {"tiles", "tiles", ArtType::TILE},
        {"misc", "misc", ArtType::MISC},
        {"intrface", "intrface", ArtType::INTERFACE},
        {"inven", "inven", ArtType::INVENTORY},
        {"heads", "heads", ArtType::HEAD},
        {"backgrnd", "backgrnd", ArtType::BACKGROUND},
        {"skilldex", "skilldex", ArtType::SKILLDEX},
    }};

    for (const auto& category : categories) {
        const std::string assetName = std::string("asset_") + category.directory;
        writeFile(root / "art" / category.directory
                / (std::string(category.prefix) + "_testmod.lst"),
            assetName + ".frm\n");
        if (category.type == ArtType::ITEM) {
            writeFile(root / "art/items/asset_items.png");
        }
    }

    DataFileSystem files;
    files.addDataPath(root);

    FissionArtRegistry registry;
    const auto report = registry.rebuild(files);

    CHECK(report.listFilesScanned == categories.size());
    CHECK(report.entriesLoaded == categories.size());
    CHECK(report.unreadableListFiles == 0);
    CHECK(report.remapDirectivesSkipped == 0);
    CHECK(report.collisions.empty());

    for (const auto& category : categories) {
        const std::string assetName = std::string("asset_") + category.directory;
        const auto entry = registry.findByIndex(category.type, makeArtIndex(assetName));
        REQUIRE(entry.has_value());
        CHECK(entry->assetBaseName == assetName);
        if (category.type == ArtType::ITEM) {
            CHECK(entry->assetName == "asset_items.frm");
            CHECK(entry->assetPath == fs::path("art/items/asset_items.frm"));
            CHECK(entry->sourceAssetPath == fs::path("art/items/asset_items.frm"));
            CHECK(registry.findByPath(category.type, "art/items/asset_items.frm").has_value());
            CHECK_FALSE(registry.findByPath(category.type, "art/items/asset_items.png").has_value());
        }
    }

    fs::remove_all(root, ec);
}

TEST_CASE("FISSION art registry keeps hashed indices and lets later mounted layers win", "[fission][art][collision]")
{
    const fs::path base = testRoot("fission_art_registry_collision_base");
    const fs::path overlay = testRoot("fission_art_registry_collision_overlay");
    std::error_code ec;
    fs::remove_all(base, ec);
    fs::remove_all(overlay, ec);

    // These distinct names intentionally collide in FISSION's 4096-slot art range.
    REQUIRE(makeArtIndex("testart4") == makeArtIndex("testart360"));
    const int index = makeArtIndex("testart4");

    writeFile(base / "art/items/items_basemod.lst", "testart4.frm\n");
    writeFile(overlay / "art/items/items_overlaymod.lst", "testart360.frm\n");

    DataFileSystem files;
    files.addDataPath(base);
    files.addDataPath(overlay);

    FissionArtRegistry registry;
    const auto report = registry.rebuild(files);

    CHECK(report.entriesLoaded == 2);
    REQUIRE(report.collisions.size() == 1);
    CHECK(report.collisions[0].index == index);
    CHECK(report.collisions[0].previousAssetName == "testart4.frm");
    CHECK(report.collisions[0].replacementAssetName == "testart360.frm");

    const auto winner = registry.findByIndex(ArtType::ITEM, index);
    REQUIRE(winner.has_value());
    CHECK(winner->assetName == "testart360.frm");
    CHECK(winner->sourceMount == overlay);
    CHECK_FALSE(registry.findByPath(ArtType::ITEM, "art/items/testart4.frm").has_value());
    CHECK(registry.findByPath(ArtType::ITEM, "art/items/testart360.frm").has_value());

    fs::remove_all(base, ec);
    fs::remove_all(overlay, ec);
}

TEST_CASE("FISSION art lists report skipped vanilla remaps and support subdirectory assets", "[fission][art][registry]")
{
    const fs::path root = testRoot("fission_art_registry_paths");
    std::error_code ec;
    fs::remove_all(root, ec);

    writeFile(root / "art/items/fission.lst",
        "# FISSION-wide assets\n"
        "@knife=custom/knife.frm\n"
        "  nested/plasma_rifle.frm  category=weapon\n");

    DataFileSystem files;
    files.addDataPath(root);

    FissionArtRegistry registry;
    const auto report = registry.rebuild(files);

    CHECK(report.listFilesScanned == 1);
    CHECK(report.entriesLoaded == 1);
    CHECK(report.remapDirectivesSkipped == 1);

    const auto entry = registry.findByIndex(ArtType::ITEM, makeArtIndex("plasma_rifle"));
    REQUIRE(entry.has_value());
    CHECK(entry->assetName == "nested/plasma_rifle.frm");
    CHECK(entry->assetPath == fs::path("art/items/nested/plasma_rifle.frm"));

    fs::remove_all(root, ec);
}

TEST_CASE("GameResources resolves FISSION extended item FIDs through the art registry", "[fission][art][resolution]")
{
    const fs::path root = testRoot("fission_art_resolution_item");
    std::error_code ec;
    fs::remove_all(root, ec);

    writeFile(root / "art/items/items.lst", "vanilla_item.frm\n");
    writeFile(root / "art/items/items_testmod.lst", "plasma_rifle.frm\n");
    writeFile(root / "art/items/vanilla_item.frm");
    writeFile(root / "art/items/plasma_rifle.frm");

    GameResources resources;
    resources.files().addDataPath(root);
    auto& resolver = resources.frmResolver();

    const uint32_t fid = extendedFid(Frm::FRM_TYPE::ITEM, makeArtIndex("plasma_rifle"));
    CHECK(resolver.resolve(fid) == "art/items/plasma_rifle.frm");
    CHECK(resolver.resolveFid("art/items/plasma_rifle.frm") == fid);
    CHECK_FALSE(resolver.resolveFid("art/items/plasma_rifle.png").has_value());

    const auto vanillaFid = resolver.resolveFid("art/items/vanilla_item.frm");
    REQUIRE(vanillaFid.has_value());
    CHECK(*vanillaFid == 0u);

    CHECK_THROWS(resolver.resolve(extendedFid(Frm::FRM_TYPE::ITEM, 4097)));

    fs::remove_all(root, ec);
}


TEST_CASE("FISSION art registry keeps PNG slots but reports that PNG decoding is not available", "[fission][art][resolution]")
{
    const fs::path root = testRoot("fission_art_resolution_png_only");
    std::error_code ec;
    fs::remove_all(root, ec);

    writeFile(root / "art/items/items_pngmod.lst", "png_only_asset.png\nfrm_with_png_override.frm\n");
    writeFile(root / "art/items/png_only_asset.png");
    writeFile(root / "art/items/frm_with_png_override.frm");
    writeFile(root / "art/items/frm_with_png_override.png");

    GameResources resources;
    resources.files().addDataPath(root);
    auto& resolver = resources.frmResolver();

    const uint32_t explicitPngFid = extendedFid(Frm::FRM_TYPE::ITEM, makeArtIndex("png_only_asset"));
    CHECK_THROWS_WITH(resolver.resolve(explicitPngFid), Catch::Matchers::ContainsSubstring("PNG art decoding is not yet supported"));
    CHECK_FALSE(resolver.resolveFid("art/items/png_only_asset.png").has_value());

    const uint32_t pngOverrideFid = extendedFid(Frm::FRM_TYPE::ITEM, makeArtIndex("frm_with_png_override"));
    CHECK_THROWS_WITH(resolver.resolve(pngOverrideFid), Catch::Matchers::ContainsSubstring("FISSION PNG art override is present"));

    fs::remove_all(root, ec);
}

TEST_CASE("FISSION art resolver handles categories without vanilla LST files", "[fission][art][resolution]")
{
    const fs::path root = testRoot("fission_art_resolution_extended_categories");
    std::error_code ec;
    fs::remove_all(root, ec);

    writeFile(root / "art/backgrnd/backgrnd_testmod.lst", "custom_background.frm\n");
    writeFile(root / "art/backgrnd/custom_background.frm");
    writeFile(root / "art/skilldex/skilldex_testmod.lst", "custom_skilldex.frm\n");
    writeFile(root / "art/skilldex/custom_skilldex.frm");

    GameResources resources;
    resources.files().addDataPath(root);
    auto& resolver = resources.frmResolver();

    const uint32_t backgroundFid = extendedFid(
        Frm::FRM_TYPE::BACKGROUND, makeArtIndex("custom_background"));
    CHECK(resolver.resolve(backgroundFid) == "art/backgrnd/custom_background.frm");
    CHECK(resolver.resolveFid("art/backgrnd/custom_background.frm") == backgroundFid);

    const uint32_t skilldexFid = extendedFid(
        Frm::FRM_TYPE::SKILLDEX, makeArtIndex("custom_skilldex"));
    CHECK(resolver.resolve(skilldexFid) == "art/skilldex/custom_skilldex.frm");
    CHECK(resolver.resolveFid("art/skilldex/custom_skilldex.frm") == skilldexFid);

    fs::remove_all(root, ec);
}

TEST_CASE("FISSION art resolver handles animation-encoded critter and head FIDs", "[fission][art][resolution]")
{
    const fs::path root = testRoot("fission_art_resolution_animated");
    std::error_code ec;
    fs::remove_all(root, ec);

    writeFile(root / "art/critters/critters.lst", "vanilla,0,0\n");
    writeFile(root / "art/critters/critters_testmod.lst", "modcritter\n");
    writeFile(root / "art/critters/modcritteraa.frm");

    writeFile(root / "art/heads/heads.lst", "vanilla_head\n");
    writeFile(root / "art/heads/heads_testmod.lst", "mod_head\n");
    writeFile(root / "art/heads/mod_headgv.frm");

    GameResources resources;
    resources.files().addDataPath(root);
    auto& resolver = resources.frmResolver();

    const uint32_t critterFid = extendedFid(Frm::FRM_TYPE::CRITTER, makeArtIndex("modcritter"));
    CHECK(resolver.resolve(critterFid) == "art/critters/modcritteraa.frm");
    CHECK(resolver.resolveFid("art/critters/modcritteraa.frm") == critterFid);
    CHECK_FALSE(resolver.resolveFid("art/critters/modcritteraa.png").has_value());

    const uint32_t headFid = extendedFid(Frm::FRM_TYPE::HEAD, makeArtIndex("mod_head"));
    CHECK(resolver.resolve(headFid) == "art/heads/mod_headgv.frm");
    CHECK(resolver.resolveFid("art/heads/mod_headgv.frm") == headFid);
    CHECK_FALSE(resolver.resolveFid("art/heads/mod_headgv.png").has_value());

    fs::remove_all(root, ec);
}

TEST_CASE("FISSION extended tile art FIDs resolve through the shared art registry", "[fission][art][tile]")
{
    const fs::path root = testRoot("fission_art_resolution_tile");
    std::error_code ec;
    fs::remove_all(root, ec);

    writeFile(root / "art/tiles/tiles_testmod.lst", "stone_floor.frm\n");
    writeFile(root / "art/tiles/stone_floor.frm");

    GameResources resources;
    resources.files().addDataPath(root);
    auto& resolver = resources.frmResolver();

    const uint32_t tileFid = extendedFid(
        Frm::FRM_TYPE::TILE, makeArtIndex("stone_floor"));
    CHECK(resolver.resolve(tileFid) == "art/tiles/stone_floor.frm");
    CHECK(resolver.resolveFid("art/tiles/stone_floor.frm") == tileFid);

    CHECK_THROWS(resolver.resolve(extendedFid(Frm::FRM_TYPE::TILE, 4097)));

    fs::remove_all(root, ec);
}


TEST_CASE("FISSION art registry reads head fidget, script and dialogue background metadata", "[fission][art][head][metadata]")
{
    const fs::path root = testRoot("fission_art_registry_head_metadata");
    std::error_code ec;
    fs::remove_all(root, ec);
    writeFile(root / "art/heads/heads_testmod.lst",
        "vault_head,3,2,1 npc_script=guardtalk bg_gvar=4567 background=4890\n");
    writeFile(root / "art/backgrnd/backgrnd_testmod.lst", "vault_bg.frm\n");

    DataFileSystem files;
    files.addDataPath(root);
    FissionArtRegistry registry;
    const auto report = registry.rebuild(files);
    CHECK(report.entriesLoaded == 2);
    CHECK(report.collisions.empty());

    const auto head = registry.findByIndex(ArtType::HEAD, makeArtIndex("vault_head"));
    REQUIRE(head.has_value());
    CHECK(head->goodFidgetCount == 3);
    CHECK(head->neutralFidgetCount == 2);
    CHECK(head->badFidgetCount == 1);
    CHECK(head->npcScript == "guardtalk");
    REQUIRE(head->backgroundGvarIndex.has_value());
    CHECK(*head->backgroundGvarIndex == 4567);
    REQUIRE(head->staticBackgroundIndex.has_value());
    CHECK(*head->staticBackgroundIndex == 4890);

    const auto background = registry.findByIndex(ArtType::BACKGROUND, makeArtIndex("vault_bg"));
    REQUIRE(background.has_value());
    CHECK(background->assetBaseName == "vault_bg");

    fs::remove_all(root, ec);
}
