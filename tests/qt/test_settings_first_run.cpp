#include <catch2/catch_test_macros.hpp>

#include "Application.h"
#include "ui/Settings.h"
#include "ui/dialogs/SettingsDialog.h"
#include "util/GameDataPathResolver.h"

#include <QGroupBox>
#include <QLabel>
#include <QMetaObject>
#include <QTemporaryDir>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <memory>

// The standalone Game Location is an engine-launch preference. It must not be
// implicitly promoted into the default resource paths used by non-project editing.

namespace {

std::filesystem::path makeInstall(const std::filesystem::path& folder) {
    std::filesystem::create_directories(folder / "data");
    std::ofstream(folder / "master.dat", std::ios::binary) << "dat";
    std::ofstream(folder / "critter.dat", std::ios::binary) << "dat";
    return folder;
}

bool lists(const std::vector<std::filesystem::path>& paths, const std::filesystem::path& wanted) {
    return std::any_of(paths.begin(), paths.end(), [&wanted](const std::filesystem::path& path) {
        std::error_code ec;
        return std::filesystem::equivalent(path, wanted, ec);
    });
}

bool statusSays(const geck::SettingsDialog& dialog, const QString& words) {
    const auto labels = dialog.findChildren<QLabel*>();
    if (std::any_of(labels.begin(), labels.end(), [&words](const QLabel* label) {
            return !label->isHidden() && label->text().contains(words);
        })) {
        return true;
    }

    // Section names such as "Standalone Game Location" are QGroupBox titles,
    // not child QLabel text.
    const auto groups = dialog.findChildren<QGroupBox*>();
    return std::any_of(groups.begin(), groups.end(), [&words](const QGroupBox* group) {
        return !group->isHidden() && group->title().contains(words);
    });
}

} // namespace

TEST_CASE("Preferences keeps the standalone Game Location separate from default game data sources", "[qt][settings]") {
    QTemporaryDir tmp;
    REQUIRE(tmp.isValid());
    const std::filesystem::path root(tmp.path().toStdU16String());
    const auto game = makeInstall(root / "SteamLibrary" / "steamapps" / "common" / "Fallout 2");
    const auto resources = root / "gecko" / "resources";
    std::filesystem::create_directories(resources / "art" / "tiles");

    auto settings = std::make_shared<geck::Settings>();
    settings->setDataPaths({ resources });
    settings->setGameDataDirectory(game);

    geck::SettingsDialog dialog(settings);
    CHECK(statusSays(dialog, "No default game data sources configured"));

    REQUIRE(QMetaObject::invokeMethod(&dialog, "onApply"));

    const auto saved = settings->getDataPaths();
    CHECK(lists(saved, resources));
    CHECK_FALSE(lists(saved, game / "master.dat"));
    CHECK_FALSE(lists(saved, game / "critter.dat"));
    CHECK_FALSE(lists(saved, game));
    CHECK_FALSE(geck::util::providesGameData(saved));
    CHECK(statusSays(dialog, "Standalone Game Location"));
}

TEST_CASE("Preferences leaves the data paths alone when one already holds a game", "[qt][settings]") {
    QTemporaryDir tmp;
    REQUIRE(tmp.isValid());
    const std::filesystem::path root(tmp.path().toStdU16String());
    const auto listedGame = makeInstall(root / "Fallout 2");
    const auto otherGame = makeInstall(root / "Other Fallout 2");

    auto expectedPaths = geck::util::expandDataPaths({ listedGame });
    // SettingsDialog always keeps the editor's bundled resources mounted as a fallback.
    // Include that default in the starting configuration so this test isolates whether the
    // Game Location is incorrectly added when a configured data path already holds a game.
    geck::util::ensureFallbackDataPath(expectedPaths, geck::Application::getResourcesPath());

    auto settings = std::make_shared<geck::Settings>();
    settings->setDataPaths(expectedPaths);
    expectedPaths = settings->getDataPaths();
    settings->setGameDataDirectory(otherGame);

    geck::SettingsDialog dialog(settings);
    CHECK_FALSE(statusSays(dialog, "No default game data sources configured"));

    REQUIRE(QMetaObject::invokeMethod(&dialog, "onApply"));

    const auto saved = settings->getDataPaths();
    CHECK(saved.size() == expectedPaths.size());
    for (const auto& path : expectedPaths) {
        CHECK(lists(saved, path));
    }
    CHECK(lists(saved, listedGame / "master.dat"));
    CHECK_FALSE(lists(saved, otherGame / "master.dat"));
    CHECK_FALSE(lists(saved, otherGame));
}
