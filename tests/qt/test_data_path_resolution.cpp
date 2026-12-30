#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QFile>
#include <QTemporaryDir>

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <string>

#include "resource/DataFileSystem.h"

namespace {

/// Create a directory tree relative to a root, including all parent directories.
void mkdirs(const QTemporaryDir& root, const QString& relativePath) {
    QDir().mkpath(root.filePath(relativePath));
}

/// Create an empty regular file, creating parent directories as needed.
void touchFile(const QTemporaryDir& root, const QString& relativePath) {
    const QString fullPath = root.filePath(relativePath);
    QDir().mkpath(QFileInfo(fullPath).path());
    QFile file(fullPath);
    file.open(QIODevice::WriteOnly);
}

void writeFile(const QTemporaryDir& root, const QString& relativePath, const QByteArray& bytes) {
    const QString fullPath = root.filePath(relativePath);
    QDir().mkpath(QFileInfo(fullPath).path());
    QFile file(fullPath);
    REQUIRE(file.open(QIODevice::WriteOnly));
    REQUIRE(file.write(bytes) == bytes.size());
}

/// Build a standard Fallout 2 data directory layout at the given root-relative path.
/// When mountable is true, only creates the data/ subdirectory (avoids empty .dat files
/// that would fail to parse when DataFileSystem tries to auto-mount them).
void createFallout2DataLayout(const QTemporaryDir& root, const QString& basePath = "", bool mountable = false) {
    const QString prefix = basePath.isEmpty() ? QString() : basePath + "/";
    mkdirs(root, prefix + "data");
    if (!mountable) {
        touchFile(root, prefix + "master.dat");
        touchFile(root, prefix + "critter.dat");
    }
}

std::filesystem::path rootPath(const QTemporaryDir& root) {
    return root.path().toStdString();
}

} // namespace

// =============================================================================
// DataFileSystem::addDataPath tests
// =============================================================================

TEST_CASE("DataFileSystem mounts a standard directory and can list files", "[paths][dfs]") {
    QTemporaryDir root;
    REQUIRE(root.isValid());

    createFallout2DataLayout(root, "", true);
    touchFile(root, "data/maps/arvillag.map");

    geck::resource::DataFileSystem dfs;
    dfs.addDataPath(rootPath(root));

    REQUIRE(dfs.exists("data/maps/arvillag.map"));
}

TEST_CASE("DataFileSystem opens and lists mounted files without assuming directory casing", "[paths][dfs]") {
    QTemporaryDir root;
    REQUIRE(root.isValid());

    writeFile(root, "proto/ITEMS/items.lst", "00000001.pro\n");
    writeFile(root, "proto/ITEMS/00000001.pro", "prototype bytes");
    writeFile(root, "art/ITEMS/RARE.frm", "frm bytes");

    geck::resource::DataFileSystem dfs;
    dfs.addDataPath(rootPath(root));

    CHECK(dfs.exists("proto/items/items.lst"));
    const auto listBytes = dfs.readRawBytes("proto/items/items.lst");
    REQUIRE(listBytes.has_value());
    CHECK(std::string(listBytes->begin(), listBytes->end()) == "00000001.pro\n");

    const auto proBytes = dfs.readRawBytes("proto/items/00000001.pro");
    REQUIRE(proBytes.has_value());
    CHECK(std::string(proBytes->begin(), proBytes->end()) == "prototype bytes");

    const auto source = dfs.sourceInfo("proto/items/00000001.pro");
    REQUIRE(source.has_value());
    CHECK(source->sourcePath == rootPath(root));

    const auto artFiles = dfs.list("art/items/*.frm");
    REQUIRE(artFiles.size() == 1);
    CHECK(artFiles.front().filename() == "RARE.frm");
}

TEST_CASE("DataFileSystem preserves mount priority across differently cased paths", "[paths][dfs]") {
    QTemporaryDir lowerPriority;
    QTemporaryDir higherPriority;
    REQUIRE(lowerPriority.isValid());
    REQUIRE(higherPriority.isValid());

    writeFile(lowerPriority, "proto/items/items.lst", "lower\n");
    writeFile(higherPriority, "PROTO/ITEMS/items.lst", "higher\n");

    geck::resource::DataFileSystem dfs;
    dfs.addDataPath(rootPath(lowerPriority));
    dfs.addDataPath(rootPath(higherPriority));

    const auto bytes = dfs.readRawBytes("proto/items/items.lst");
    REQUIRE(bytes.has_value());
    CHECK(std::string(bytes->begin(), bytes->end()) == "higher\n");

    const auto source = dfs.sourceInfo("proto/items/items.lst");
    REQUIRE(source.has_value());
    CHECK(source->sourcePath == rootPath(higherPriority));
}

TEST_CASE("DataFileSystem enumeration deduplicates case variants using mount priority", "[paths][dfs]") {
    QTemporaryDir lowerPriority;
    QTemporaryDir higherPriority;
    REQUIRE(lowerPriority.isValid());
    REQUIRE(higherPriority.isValid());

    writeFile(lowerPriority, "maps/shared.map", "base-map");
    writeFile(higherPriority, "MAPS/shared.map", "project-map");
    writeFile(higherPriority, "MAPS/project_only.map", "project-only");

    geck::resource::DataFileSystem dfs;
    dfs.addDataPath(rootPath(lowerPriority));
    dfs.addDataPath(rootPath(higherPriority));

    const auto listedMaps = dfs.list("maps/*.map");
    std::size_t sharedCount = 0;
    bool foundProjectSpelling = false;
    for (const auto& path : listedMaps) {
        std::string normalized = path.generic_string();
        std::transform(normalized.begin(), normalized.end(), normalized.begin(), [](unsigned char ch) {
            return static_cast<char>(std::tolower(ch));
        });
        if (normalized == "/maps/shared.map") {
            ++sharedCount;
            foundProjectSpelling = path.generic_string() == "/MAPS/shared.map";
        }
    }
    CHECK(sharedCount == 1);
    CHECK(foundProjectSpelling);

    const auto bytes = dfs.readRawBytes("maps/shared.map");
    REQUIRE(bytes.has_value());
    CHECK(std::string(bytes->begin(), bytes->end()) == "project-map");
    const auto source = dfs.sourceInfo("maps/shared.map");
    REQUIRE(source.has_value());
    CHECK(source->sourcePath == rootPath(higherPriority));
}

TEST_CASE("DataFileSystem mounts a .dat file path", "[paths][dfs]") {
    QTemporaryDir root;
    REQUIRE(root.isValid());

    // We can't easily create a valid .dat file, but we can verify addDataPath
    // does not crash on a non-existent .dat (it should log an error and return)
    geck::resource::DataFileSystem dfs;
    const auto fakeDat = rootPath(root) / "nonexistent.dat";
    dfs.addDataPath(fakeDat);

    // Should not crash and the VFS should have no files
    REQUIRE(dfs.list("*").empty());
}

TEST_CASE("DataFileSystem skips empty resolved mount roots", "[paths][dfs]") {
    geck::resource::DataFileSystem dfs;

    // Empty path should be handled gracefully
    dfs.addDataPath(std::filesystem::path{});
    REQUIRE(dfs.list("*").empty());
}

#ifdef __APPLE__

TEST_CASE("DataFileSystem resolves macOS .app bundle to GOG wrapper path", "[paths][dfs][macos]") {
    QTemporaryDir root;
    REQUIRE(root.isValid());

    const QString gogPath = "Test.app/Contents/Resources/game/Fallout 2.app/Contents/Resources/drive_c/Program Files/GOG.com/Fallout 2";
    createFallout2DataLayout(root, gogPath, true);
    touchFile(root, gogPath + "/data/maps/test.map");

    geck::resource::DataFileSystem dfs;
    dfs.addDataPath(rootPath(root) / "Test.app");

    REQUIRE(dfs.exists("data/maps/test.map"));
}

TEST_CASE("DataFileSystem rejects macOS .app bundle with data/ but no GOG wrapper", "[paths][dfs][macos]") {
    QTemporaryDir root;
    REQUIRE(root.isValid());

    // This mimics the CrossOver wrapper case where the .app has a data/ directory
    // but no actual Fallout 2 game data in the GOG wrapper path
    mkdirs(root, "Fake.app/data");
    touchFile(root, "Fake.app/data/maps/test.map");

    geck::resource::DataFileSystem dfs;
    dfs.addDataPath(rootPath(root) / "Fake.app");

    // Should NOT mount the .app root (which would cause symlink traversal issues)
    REQUIRE_FALSE(dfs.exists("data/maps/test.map"));
}

#endif // __APPLE__

// =============================================================================
// Edge cases
// =============================================================================

TEST_CASE("DataFileSystem handles multiple addDataPath calls", "[paths][dfs]") {
    QTemporaryDir root1;
    QTemporaryDir root2;
    REQUIRE(root1.isValid());
    REQUIRE(root2.isValid());

    createFallout2DataLayout(root1, "", true);
    touchFile(root1, "data/maps/map1.map");

    createFallout2DataLayout(root2, "", true);
    touchFile(root2, "data/maps/map2.map");

    geck::resource::DataFileSystem dfs;
    dfs.addDataPath(rootPath(root1));
    dfs.addDataPath(rootPath(root2));

    REQUIRE(dfs.exists("data/maps/map1.map"));
    REQUIRE(dfs.exists("data/maps/map2.map"));
}

TEST_CASE("A project workspace mount preserves maps paths and overrides base-game maps", "[paths][dfs][project]") {
    QTemporaryDir base;
    QTemporaryDir project;
    REQUIRE(base.isValid());
    REQUIRE(project.isValid());

    // A project has the same top-level resource layout as the game, but no engine DATs.
    createFallout2DataLayout(base, "", true);
    createFallout2DataLayout(project, "", true);
    touchFile(base, "maps/shared.map");
    touchFile(project, "maps/shared.map");
    touchFile(project, "maps/project_only.map");

    geck::resource::DataFileSystem dfs;
    dfs.addDataPath(rootPath(base));
    dfs.addDataPath(rootPath(project));

    REQUIRE(dfs.exists("maps/shared.map"));
    const auto source = dfs.sourceInfo("maps/shared.map");
    REQUIRE(source.has_value());
    CHECK(source->sourcePath.lexically_normal() == rootPath(project).lexically_normal());

    const auto maps = dfs.list("*.map");
    bool hasProjectRelativePath = false;
    bool hasStrippedPath = false;
    for (const auto& map : maps) {
        const auto relative = map.has_root_directory() ? map.relative_path() : map;
        hasProjectRelativePath = hasProjectRelativePath || relative == "maps/shared.map";
        hasStrippedPath = hasStrippedPath || relative == "shared.map";
    }
    CHECK(hasProjectRelativePath);
    CHECK_FALSE(hasStrippedPath);
}

TEST_CASE("DataFileSystem clear removes all mounted paths", "[paths][dfs]") {
    QTemporaryDir root;
    REQUIRE(root.isValid());

    createFallout2DataLayout(root, "", true);
    touchFile(root, "data/maps/test.map");

    geck::resource::DataFileSystem dfs;
    dfs.addDataPath(rootPath(root));
    REQUIRE(dfs.exists("data/maps/test.map"));

    dfs.clear();
    REQUIRE_FALSE(dfs.exists("data/maps/test.map"));
}
