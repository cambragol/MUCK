#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <filesystem>
#include <string>
#include <vector>

#include "util/GameDataPathResolver.h"

#include "support/TempFile.h"

using geck::test::TempDir;
using geck::test::writeFile;

namespace {

void mkdirs(const std::filesystem::path& path) {
    std::filesystem::create_directories(path);
}

void createFallout2DataLayout(const std::filesystem::path& base) {
    mkdirs(base / "data");
    writeFile(base / "master.dat", "");
    writeFile(base / "critter.dat", "");
}

} // namespace

// =============================================================================
// hasFallout2DataLayout
// =============================================================================

TEST_CASE("hasFallout2DataLayout recognises a data/ folder or any engine archive", "[game_data_path_resolver]") {
    CHECK_FALSE(geck::util::hasFallout2DataLayout("/nonexistent/path"));

    // The one entry created in an otherwise empty folder ("" creates nothing; a trailing '/' a folder).
    const auto [entry, expected] = GENERATE(table<std::string, bool>({
        { "", false },
        { "data/", true },
        { "master.dat", true },
        { "critter.dat", true },
        { "patch000.dat", true },
    }));
    INFO("entry: " << entry);
    const geck::test::TempDir tmp{ "gdpr" };
    if (entry.ends_with('/')) {
        mkdirs(tmp.path() / entry);
    } else if (!entry.empty()) {
        writeFile(tmp.path() / entry, "");
    }
    CHECK(geck::util::hasFallout2DataLayout(tmp.path()) == expected);
}

// =============================================================================
// looseDataDirectory
// =============================================================================

TEST_CASE("looseDataDirectory is the install root's data folder", "[game_data_path_resolver]") {
    const geck::test::TempDir tmp{ "gdpr" };
    createFallout2DataLayout(tmp.path());

    CHECK(geck::util::looseDataDirectory(tmp.path()) == tmp.path() / "data");
}

TEST_CASE("looseDataDirectory falls back to the root of a DAT-only install", "[game_data_path_resolver]") {
    const geck::test::TempDir tmp{ "gdpr" };
    writeFile(tmp.path() / "master.dat", "");

    CHECK(geck::util::looseDataDirectory(tmp.path()) == tmp.path());
}

// Appending `data` is only safe because a resolved game root is never a data folder itself, and a
// data folder is only recognisable by its company: it holds a `data` folder of its own (ai.txt,
// city.txt, ...) and so satisfies hasFallout2DataLayout exactly like an install root does.
TEST_CASE("a data folder resolves to its install root even though it looks like one", "[game_data_path_resolver]") {
    const geck::test::TempDir tmp{ "gdpr" };
    createFallout2DataLayout(tmp.path());
    mkdirs(tmp.path() / "data/data");
    mkdirs(tmp.path() / "data/proto");

    const auto root = geck::util::resolveGameDataRoot(tmp.path() / "data");
    REQUIRE(root.has_value());
    CHECK(*root == tmp.path());
    CHECK(geck::util::looseDataDirectory(*root) == tmp.path() / "data"); // and back, not data/data
}

// The counterpart to the append: a folder that ships loose data WITHOUT the engine's archives is the
// data itself (a standalone data tree, or a mod overlay adding files under data/). Descending on its
// `data` folder would bury art/, proto/ and the rest.
TEST_CASE("looseDataDirectory leaves a data tree that is not an install alone", "[game_data_path_resolver]") {
    const geck::test::TempDir tmp{ "gdpr" };
    mkdirs(tmp.path() / "art/scenery");
    mkdirs(tmp.path() / "data"); // its own data/ (ai.txt, city.txt, ...), not an install's

    CHECK(geck::util::looseDataDirectory(tmp.path()) == tmp.path());
}

// =============================================================================
// resolveGameDataRoot
// =============================================================================

TEST_CASE("resolveGameDataRoot rejects an empty, unrecognised or missing path", "[game_data_path_resolver]") {
    const geck::test::TempDir tmp{ "gdpr" }; // empty: no data layout
    CHECK_FALSE(geck::util::resolveGameDataRoot(std::filesystem::path{}).has_value());
    CHECK_FALSE(geck::util::resolveGameDataRoot(tmp.path()).has_value());
    CHECK_FALSE(geck::util::resolveGameDataRoot("/nonexistent/path/to/nowhere").has_value());
}

TEST_CASE("resolveGameDataRoot returns .dat files as-is", "[game_data_path_resolver]") {
    const geck::test::TempDir tmp{ "gdpr" };
    writeFile(tmp.path() / "master.dat", "");
    const auto datPath = tmp.path() / "master.dat";

    auto result = geck::util::resolveGameDataRoot(datPath);
    REQUIRE(result.has_value());
    CHECK(*result == datPath);
}

TEST_CASE("resolveGameDataRoot returns standard Fallout 2 directory unchanged", "[game_data_path_resolver]") {
    const geck::test::TempDir tmp{ "gdpr" };
    createFallout2DataLayout(tmp.path());

    auto result = geck::util::resolveGameDataRoot(tmp.path());
    REQUIRE(result.has_value());
    CHECK(*result == tmp.path());
}

TEST_CASE("resolveGameDataRoot strips trailing 'data' directory component", "[game_data_path_resolver]") {
    const geck::test::TempDir tmp{ "gdpr" };
    createFallout2DataLayout(tmp.path());

    auto result = geck::util::resolveGameDataRoot(tmp.path() / "data");
    REQUIRE(result.has_value());
    CHECK(*result == tmp.path());
}

TEST_CASE("resolveGameDataRoot resolves a 'Resources' directory with a valid layout to itself", "[game_data_path_resolver][macos]") {
    const geck::test::TempDir tmp{ "gdpr" };
    const auto resourcesDir = tmp.path() / "Resources";
    createFallout2DataLayout(resourcesDir);

    auto result = geck::util::resolveGameDataRoot(resourcesDir);
    REQUIRE(result.has_value());
    // Should NOT be treated as a macOS bundle — it resolves to itself
    CHECK(*result == resourcesDir);
}

// =============================================================================
// pathsEquivalent
// =============================================================================

TEST_CASE("pathsEquivalent compares paths by the game root they resolve to", "[game_data_path_resolver]") {
    const geck::test::TempDir tmp{ "gdpr" };

    SECTION("identical paths") {
        createFallout2DataLayout(tmp.path());
        CHECK(geck::util::pathsEquivalent(tmp.path(), tmp.path()));
    }

    SECTION("an install root and its data folder") {
        createFallout2DataLayout(tmp.path());
        CHECK(geck::util::pathsEquivalent(tmp.path(), tmp.path() / "data"));
    }

    SECTION("unrelated folders") {
        mkdirs(tmp.path() / "a");
        mkdirs(tmp.path() / "b");
        CHECK_FALSE(geck::util::pathsEquivalent(tmp.path() / "a", tmp.path() / "b"));
    }
}

// =============================================================================
// expandDataPaths
// =============================================================================

TEST_CASE("expandDataPaths makes a folder's DATs explicit, ordered entries", "[game_data_path_resolver]") {
    const geck::test::TempDir tmp{ "gdpr" };
    writeFile(tmp.path() / "master.dat", "x");
    writeFile(tmp.path() / "critter.dat", "x");

    // The folder alone, or with one of its DATs already listed: the explicit duplicate is dropped.
    const bool listMasterToo = GENERATE(false, true);
    std::vector<std::filesystem::path> in{ tmp.path() };
    if (listMasterToo) {
        in.push_back(tmp.path() / "master.dat");
    }

    const auto out = geck::util::expandDataPaths(in);
    REQUIRE(out.size() == 3);
    CHECK(out[0] == tmp.path() / "master.dat"); // DATs first so the folder's loose files (last) override them
    CHECK(out[1] == tmp.path() / "critter.dat");
    CHECK(out[2] == tmp.path());
}

TEST_CASE("expandDataPaths passes a .dat entry through unchanged", "[game_data_path_resolver]") {
    const geck::test::TempDir tmp{ "gdpr" };
    writeFile(tmp.path() / "master.dat", "x");
    const auto datEntry = tmp.path() / "master.dat";

    const auto out = geck::util::expandDataPaths({ datEntry });
    REQUIRE(out.size() == 1);
    CHECK(out[0] == datEntry);
}

TEST_CASE("expandDataPaths leaves a DAT-less folder alone", "[game_data_path_resolver]") {
    const geck::test::TempDir tmp{ "gdpr" };
    const auto out = geck::util::expandDataPaths({ tmp.path() });
    REQUIRE(out.size() == 1);
    CHECK(out[0] == tmp.path());
}

// =============================================================================
// macOS bundle tests
// =============================================================================

#ifdef __APPLE__

TEST_CASE("resolveGameDataRoot resolves macOS .app GOG bundle to wrapped game root", "[game_data_path_resolver][macos]") {
    const geck::test::TempDir tmp{ "gdpr" };
    const std::filesystem::path gogPath = "Fallout 2.app/Contents/Resources/game/Fallout 2.app/Contents/Resources/drive_c/Program Files/GOG.com/Fallout 2";
    createFallout2DataLayout(tmp.path() / gogPath);

    auto result = geck::util::resolveGameDataRoot(tmp.path() / "Fallout 2.app");
    REQUIRE(result.has_value());
    CHECK(*result == tmp.path() / gogPath);
}

TEST_CASE("resolveGameDataRoot rejects macOS .app bundle without GOG wrapper", "[game_data_path_resolver][macos]") {
    const geck::test::TempDir tmp{ "gdpr" };
    mkdirs(tmp.path() / "Fallout 2.app/data");
    mkdirs(tmp.path() / "Fallout 2.app/Contents/Resources");

    auto result = geck::util::resolveGameDataRoot(tmp.path() / "Fallout 2.app");
    CHECK_FALSE(result.has_value());
}

TEST_CASE("resolveGameDataRoot resolves Contents/Resources path to GOG wrapper", "[game_data_path_resolver][macos]") {
    const geck::test::TempDir tmp{ "gdpr" };
    const std::filesystem::path gogPath = "MyApp.app/Contents/Resources/game/Fallout 2.app/Contents/Resources/drive_c/Program Files/GOG.com/Fallout 2";
    createFallout2DataLayout(tmp.path() / gogPath);

    auto result = geck::util::resolveGameDataRoot(tmp.path() / "MyApp.app/Contents/Resources");
    REQUIRE(result.has_value());
    CHECK(*result == tmp.path() / gogPath);
}

TEST_CASE("resolveGameDataRoot rejects Contents/Resources path without GOG wrapper", "[game_data_path_resolver][macos]") {
    const geck::test::TempDir tmp{ "gdpr" };
    mkdirs(tmp.path() / "MyApp.app/Contents/Resources");

    auto result = geck::util::resolveGameDataRoot(tmp.path() / "MyApp.app/Contents/Resources");
    CHECK_FALSE(result.has_value());
}

TEST_CASE("resolveGameDataRoot does not treat a 'Resources' directory outside .app/Contents as a bundle", "[game_data_path_resolver][macos]") {
    const geck::test::TempDir tmp{ "gdpr" };
    // SomeDir/Contents/Resources — but SomeDir doesn't have .app extension
    const auto resourcesDir = tmp.path() / "SomeDir/Contents/Resources";
    createFallout2DataLayout(resourcesDir);

    auto result = geck::util::resolveGameDataRoot(resourcesDir);
    REQUIRE(result.has_value());
    // Should resolve to itself (valid data layout), not be treated as a bundle
    CHECK(*result == resourcesDir);
}

#endif // __APPLE__

TEST_CASE("ensureFallbackDataPath inserts a missing fallback at the lowest priority", "[game_data_path_resolver]") {
    const geck::test::TempDir tmp{ "gdpr" };
    const auto gameDir = tmp.path() / "game";
    const auto resourcesDir = tmp.path() / "resources";
    mkdirs(gameDir);
    mkdirs(resourcesDir);

    std::vector<std::filesystem::path> paths = { gameDir, gameDir / "master.dat" };
    geck::util::ensureFallbackDataPath(paths, resourcesDir);

    REQUIRE(paths.size() == 3);
    // Stored order is lowest-priority-first (the VFS resolves last-mounted-wins), so the
    // gap-filling fallback must land at the front — user data keeps overriding it.
    CHECK(paths.front() == resourcesDir);
    CHECK(paths.back() == gameDir / "master.dat");
}

TEST_CASE("ensureFallbackDataPath does not duplicate an already-listed fallback", "[game_data_path_resolver]") {
    const geck::test::TempDir tmp{ "gdpr" };
    const auto resourcesDir = tmp.path() / "resources";
    mkdirs(resourcesDir);

    SECTION("exact same path") {
        std::vector<std::filesystem::path> paths = { resourcesDir };
        geck::util::ensureFallbackDataPath(paths, resourcesDir);
        CHECK(paths.size() == 1);
    }

    SECTION("non-normal form of the same directory") {
        std::vector<std::filesystem::path> paths = { tmp.path() / "." / "resources" };
        geck::util::ensureFallbackDataPath(paths, resourcesDir);
        CHECK(paths.size() == 1);
    }
}

TEST_CASE("ensureFallbackDataPath skips a fallback directory that does not exist", "[game_data_path_resolver]") {
    const geck::test::TempDir tmp{ "gdpr" };
    std::vector<std::filesystem::path> paths = { tmp.path() };
    geck::util::ensureFallbackDataPath(paths, tmp.path() / "no_such_dir");
    CHECK(paths.size() == 1);
}

// =============================================================================
// First-run setup: the Game Location as game data, and Steam libraries on other drives
// =============================================================================

TEST_CASE("providesGameData: a master.dat entry or a folder of loose game data, not a folder holding a DAT", "[paths]") {
    const geck::test::TempDir tmp{ "provides-game-data" };
    const auto game = tmp.path() / "Fallout 2";
    createFallout2DataLayout(game);
    const auto resources = tmp.path() / "gecko" / "resources";
    writeFile(resources / "art" / "tiles" / "blank.frm", "");

    REQUIRE_FALSE(geck::util::providesGameData({}));
    REQUIRE_FALSE(geck::util::providesGameData({ resources }));
    // DataFileSystem mounts a folder's loose files only; its master.dat is an entry of its own.
    REQUIRE_FALSE(geck::util::providesGameData({ resources, game }));
    REQUIRE(geck::util::providesGameData({ resources, game / "master.dat", game }));
    REQUIRE_FALSE(geck::util::providesGameData({ tmp.path() / "gone" / "master.dat" }));

    const auto extracted = tmp.path() / "extracted";
    writeFile(extracted / "color.pal", "");
    writeFile(extracted / "art" / "tiles" / "tiles.lst", "");
    REQUIRE(geck::util::providesGameData({ resources, extracted }));
}

TEST_CASE("gameLocationDataPaths lists an install the way Add Path does, from any of its spellings", "[paths]") {
    const geck::test::TempDir tmp{ "game-location-data-paths" };
    const auto game = tmp.path() / "Fallout 2";
    createFallout2DataLayout(game);
    writeFile(game / "fallout2.exe", "");
    const std::vector<std::filesystem::path> expected{ game / "master.dat", game / "critter.dat", game };

    REQUIRE(geck::util::gameLocationDataPaths(game) == expected);
    REQUIRE(geck::util::gameLocationDataPaths(game / "data") == expected);
    REQUIRE(geck::util::gameLocationDataPaths(game / "fallout2.exe") == expected);

    REQUIRE(geck::util::gameLocationDataPaths({}).empty());
    REQUIRE(geck::util::gameLocationDataPaths(tmp.path() / "nowhere").empty());
    const auto modOnly = tmp.path() / "mod";
    mkdirs(modOnly / "data");
    REQUIRE(geck::util::gameLocationDataPaths(modOnly).empty()); // no master.dat: not a game
}

TEST_CASE("withBaseGameDataPaths puts the game above the bundled resources and below everything else", "[paths]") {
    const std::filesystem::path resources = "E:/gecko/resources";
    const std::filesystem::path mod = "D:/mods/foc";
    const std::vector<std::filesystem::path> game{ "D:/Fallout 2/master.dat", "D:/Fallout 2/critter.dat", "D:/Fallout 2" };

    // Spelled the way the friend's settings had it: mixed separators.
    const std::vector<std::filesystem::path> start{ "E:/gecko\\resources", mod };
    const auto out = geck::util::withBaseGameDataPaths(start, game, resources);
    REQUIRE(out == std::vector<std::filesystem::path>{ "E:/gecko\\resources", game[0], game[1], game[2], mod });

    // Nothing listed twice when part of the game is there already.
    const auto again = geck::util::withBaseGameDataPaths({ resources, game[2] }, game, resources);
    REQUIRE(again == std::vector<std::filesystem::path>{ resources, game[0], game[1], game[2] });

    // A folder whose name only starts like the resources folder is not inside it.
    const auto lookalike = geck::util::withBaseGameDataPaths({ "E:/gecko/resources-old" }, game, resources);
    REQUIRE(lookalike.front() == game[0]);
}

TEST_CASE("parseSteamLibraryFolders reads the current libraryfolders.vdf", "[paths][steam]") {
    const std::string vdf = R"("libraryfolders"
{
	"0"
	{
		"path"		"C:\\Program Files (x86)\\Steam"
		"label"		""
		"apps"
		{
			"228980"		"1"
		}
	}
	"1"
	{
		"path"		"D:\\SteamLibrary"
		"apps"
		{
			"38410"		"6"
		}
	}
}
)";
    const auto folders = geck::util::parseSteamLibraryFolders(vdf);
    REQUIRE(folders == std::vector<std::filesystem::path>{ "C:\\Program Files (x86)\\Steam", "D:\\SteamLibrary" });
}

TEST_CASE("parseSteamLibraryFolders reads the pre-2021 libraryfolders.vdf", "[paths][steam]") {
    const std::string vdf = R"("LibraryFolders"
{
	"TimeNextStatsReport"		"1612345678"
	"ContentStatsID"		"-1234567890"
	"1"		"D:\\SteamLibrary"
	"2"		"E:\\Games\\Steam \"Two\""
}
)";
    const auto folders = geck::util::parseSteamLibraryFolders(vdf);
    REQUIRE(folders == std::vector<std::filesystem::path>{ "D:\\SteamLibrary", "E:\\Games\\Steam \"Two\"" });
    REQUIRE(geck::util::parseSteamLibraryFolders("").empty());
    REQUIRE(geck::util::parseSteamLibraryFolders("\"libraryfolders\" { \"0\" {").empty());
}

TEST_CASE("steamLibraryFolders finds a Fallout 2 in a library on another drive", "[paths][steam]") {
    const geck::test::TempDir tmp{ "steam-library-folders" };
    const auto steam = tmp.path() / "Steam";
    const auto library = tmp.path() / "SteamLibrary";
    const auto game = library / "steamapps" / "common" / "Fallout 2";
    createFallout2DataLayout(game);
    mkdirs(steam / "steamapps");
    {
        std::string escaped;
        for (const char ch : library.u8string()) {
            if (ch == '\\') {
                escaped += "\\\\";
            } else {
                escaped += static_cast<char>(ch);
            }
        }
        std::ofstream vdf(steam / "steamapps" / "libraryfolders.vdf", std::ios::binary);
        vdf << "\"libraryfolders\"\n{\n\t\"0\"\n\t{\n\t\t\"path\"\t\t\"" << escaped << "\"\n\t}\n}\n";
    }

    const auto folders = geck::util::steamLibraryFolders(steam);
    REQUIRE(folders.size() == 2);
    REQUIRE(folders[0] == steam);
    REQUIRE(std::filesystem::equivalent(folders[1], library));
    REQUIRE(geck::util::hasFallout2DataLayout(folders[1] / "steamapps" / "common" / "Fallout 2"));

    // A Steam install with no library file is still its own library.
    REQUIRE(geck::util::steamLibraryFolders(library) == std::vector<std::filesystem::path>{ library });
}

TEST_CASE("gameProgram finds the program Play starts in a game's folder", "[paths][play]") {
    const geck::test::TempDir tmp{ "game-program" };
    const auto game = tmp.path() / "Fallout 2";
    createFallout2DataLayout(game);
    REQUIRE(geck::util::gameProgram(game).empty());

    const auto put = [](const std::filesystem::path& file) { std::ofstream(file) << "exe"; };
    put(game / "fallout2.exe");
    REQUIRE(geck::util::gameProgram(game) == game / "fallout2.exe");
    put(game / "fallout2-ce.exe");
    REQUIRE(geck::util::gameProgram(game) == game / "fallout2-ce.exe"); // it opens a map with nothing added to it
    REQUIRE(geck::util::gameProgram(game / "fallout2.exe") == game / "fallout2.exe");
    REQUIRE(geck::util::gameProgram("/Applications/Fallout 2.app") == "/Applications/Fallout 2.app");
}

TEST_CASE("GOG's Fallout 2 is known by its number or its name", "[paths][play]") {
    REQUIRE(geck::util::isGogFallout2("2", ""));
    REQUIRE(geck::util::isGogFallout2("1207659119", ""));
    REQUIRE(geck::util::isGogFallout2("1440151285", "Fallout 2 Classic"));
    REQUIRE(geck::util::isGogFallout2("5", "FALLOUT 2"));
    REQUIRE_FALSE(geck::util::isGogFallout2("1", "Fallout"));
    REQUIRE_FALSE(geck::util::isGogFallout2("7", "Fallout 2077"));
    REQUIRE_FALSE(geck::util::isGogFallout2("3", "Fallout Tactics"));
}
