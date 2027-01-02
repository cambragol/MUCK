#include <catch2/catch_test_macros.hpp>
#include <spdlog/logger.h>
#include <spdlog/sinks/base_sink.h>
#include <spdlog/spdlog.h>

#include "format/lst/Lst.h"
#include "format/pro/Pro.h"
#include "writer/pro/ProWriter.h"
#include "resource/ExternalResourceSourceManager.h"
#include "resource/GameResources.h"
#include "support/Fixtures.h"
#include "ui/panels/ObjectPalettePanel.h"
#include "pattern/PatternLibrary.h"
#include "pattern/PatternSerializer.h"
#include "pattern/PatternThumbnail.h"
#include "pattern/PatternProjectCompatibility.h"
#include "editor/HexagonGrid.h"
#include "project/Project.h"
#include "resource/MapCompleteness.h"
#include "ui/assets/ModToolsRunner.h"
#include "ui/Settings.h"
#include "ui/dialogs/MakeTilesDialog.h"
#include "ui/dialogs/MapBrowserDialog.h"
#include "ui/dialogs/PatternBrowserDialog.h"

#include <QDialogButtonBox>
#include <QJsonArray>
#include <QJsonObject>
#include <QPushButton>

#include <QCheckBox>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QStandardPaths>
#include <QFileInfo>
#include <QFileSystemModel>
#include <QSortFilterProxyModel>
#include <QLabel>
#include <QListWidget>
#include <QTreeView>
#include <QComboBox>
#include <QImage>
#include <QPixmapCache>
#include <QLineEdit>
#include <QSpinBox>
#include <QTemporaryDir>
#include <QTest>
#include <QTabWidget>

#include <filesystem>
#include <fstream>
#include <memory>
#include <mutex>
#include <string>
#include <vector>
#include <system_error>

// The object palette's Game list shows another game's pieces from a resource set of its own, and
// bringing one into the mod mounts an overlay whose lists replace the ones already read.

namespace {

class CapturedPatternLogSink final : public spdlog::sinks::base_sink<std::mutex> {
public:
    std::vector<std::string> messages;

protected:
    void sink_it_(const spdlog::details::log_msg& message) override {
        spdlog::memory_buf_t formatted;
        this->formatter_->format(message, formatted);
        messages.emplace_back(formatted.data(), formatted.size());
    }
    void flush_() override {}
};

class PatternLoggerSinkScope final {
public:
    explicit PatternLoggerSinkScope(spdlog::sink_ptr sink)
        : _logger(spdlog::default_logger())
        , _previousSinks(_logger->sinks())
        , _previousLevel(_logger->level()) {
        _logger->sinks().push_back(std::move(sink));
        _logger->set_level(spdlog::level::warn);
    }
    ~PatternLoggerSinkScope() {
        _logger->sinks() = std::move(_previousSinks);
        _logger->set_level(_previousLevel);
    }
    PatternLoggerSinkScope(const PatternLoggerSinkScope&) = delete;
    PatternLoggerSinkScope& operator=(const PatternLoggerSinkScope&) = delete;
private:
    std::shared_ptr<spdlog::logger> _logger;
    std::vector<spdlog::sink_ptr> _previousSinks;
    spdlog::level::level_enum _previousLevel;
};

void write(const std::filesystem::path& path, const std::string& text) {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream(path, std::ios::binary) << text;
}

/// A loose-file "game": the test palette, and an items list naming the drug proto fixture.
std::filesystem::path makeGame(const std::filesystem::path& root) {
    std::filesystem::create_directories(root / "proto" / "items");
    std::filesystem::copy_file(geck::test::dataPath("color.pal"), root / "color.pal");
    std::filesystem::copy_file(geck::test::dataPath("test_item_drug_radx.pro"), root / "proto" / "items" / "00000001.pro");
    write(root / "proto" / "items" / "items.lst", "00000001.pro\r\n");
    return root;
}


// The Pattern Library's trees show their folder model through a sort layer (numbers as numbers):
// the index of a folder, and the folder of an index, go through it.
QModelIndex folderIndex(QTreeView* tree, const QString& path) {
    auto* order = qobject_cast<QSortFilterProxyModel*>(tree->model());
    REQUIRE(order != nullptr);
    auto* files = qobject_cast<QFileSystemModel*>(order->sourceModel());
    REQUIRE(files != nullptr);
    return order->mapFromSource(files->index(path));
}

QFileSystemModel* folderModel(QTreeView* tree) {
    auto* order = qobject_cast<QSortFilterProxyModel*>(tree->model());
    return order ? qobject_cast<QFileSystemModel*>(order->sourceModel()) : nullptr;
}

/// Open the tree down to `path` (each folder above it expanded) and select it.
void revealFolder(QTreeView* tree, const QString& root, const QString& below) {
    QString at = root;
    for (const QString& part : below.split('/')) {
        at = QDir(at).filePath(part);
        tree->expand(folderIndex(tree, QFileInfo(at).path()));
    }
    tree->setCurrentIndex(folderIndex(tree, at));
}

QStringList gridNames(const QListWidget* grid) {
    QStringList names;
    for (int i = 0; i < grid->count(); ++i) {
        names << grid->item(i)->text();
    }
    return names;
}

/// Double-click (activate) the grid's tile named `name`; false when there is none.
bool activateTile(QListWidget* grid, const QString& name) {
    for (int i = 0; i < grid->count(); ++i) {
        if (grid->item(i)->text() == name) {
            Q_EMIT grid->itemActivated(grid->item(i));
            return true;
        }
    }
    return false;
}

/// The note above the Pattern Library's trees about another game's stamps, or empty when hidden.
QString gameNote(const QDialog& dialog) {
    for (auto* label : dialog.findChildren<QLabel*>()) {
        if (!label->isHidden() && label->text().startsWith("Stamps from")) {
            return label->text();
        }
    }
    return {};
}

QString currentFolderName(QTreeView* tree) {
    auto* order = qobject_cast<QSortFilterProxyModel*>(tree->model());
    return QFileInfo(folderModel(tree)->filePath(order->mapToSource(tree->currentIndex()))).fileName();
}

} // namespace

TEST_CASE("forget makes a list read again and keeps the old copy alive", "[qt][othergames]") {
    QTemporaryDir tmp;
    REQUIRE(tmp.isValid());
    const std::filesystem::path base(tmp.path().toStdU16String());
    const auto game = base / "game";
    const auto overlay = base / "overlay";
    write(game / "proto" / "scenery" / "scenery.lst", "00000001.pro\r\n");
    write(overlay / "proto" / "scenery" / "scenery.lst", "00000001.pro\r\n00000002.pro\r\n");

    geck::resource::GameResources resources;
    resources.files().addDataPath(game);
    const auto* before = resources.repository().load<geck::Lst>("proto/scenery/scenery.lst");
    REQUIRE(before->list().size() == 1);

    resources.files().addDataPath(overlay);
    CHECK(resources.repository().load<geck::Lst>("proto/scenery/scenery.lst") == before); // still cached

    resources.repository().forget("/PROTO/Scenery/scenery.lst"); // any spelling of the key
    const auto* after = resources.repository().load<geck::Lst>("proto/scenery/scenery.lst");
    CHECK(after != before);
    CHECK(after->list().size() == 2);
    CHECK(before->list().size() == 1); // the old copy is still readable
}

TEST_CASE("The object palette releases cached other-game resources", "[qt][othergames]") {
    QTemporaryDir tmp;
    REQUIRE(tmp.isValid());
    const std::filesystem::path base(tmp.path().toStdU16String());
    const auto other = makeGame(base / "other");

    geck::resource::GameResources own;
    geck::ObjectPalettePanel palette(own);
    palette.setOtherGameLayersProvider(
        [&other](const QString&, QString*) -> std::optional<geck::ObjectPalettePanel::OtherGameData> {
            geck::ObjectPalettePanel::OtherGameData data;
            data.layers = { other };
            return data;
        });

    auto* loaded = palette.otherGameResources("other", "Other Game");
    REQUIRE(loaded != nullptr);
    CHECK(loaded->files().exists("proto/items/items.lst"));
    palette.releaseOtherGames();
    CHECK(palette.otherGameResources("other", "Other Game") != nullptr);
}

TEST_CASE("Project Pattern Library stores project stamps privately and identifies incompatible origins", "[qt][othergames][project][pattern]") {
    QTemporaryDir tmp;
    REQUIRE(tmp.isValid());

    geck::project::ProjectDescriptor descriptor;
    descriptor.displayName = "Sonora Pattern Test";
    descriptor.internalName = "SonoraPatternTest";
    descriptor.target = geck::project::TargetProfileId::FissionSonora;
    // Project::createWorkspace() creates the workspace root, so keep it below the
    // already-existing QTemporaryDir rather than using the temporary directory itself.
    geck::project::Project project = geck::project::Project::create(descriptor,
        std::filesystem::path(tmp.path().toStdU16String()) / "SonoraPatternTest");
    std::string projectError;
    const bool workspaceCreated = project.createWorkspace(&projectError);
    INFO("Project workspace creation failed: " << projectError);
    REQUIRE(workspaceCreated);

    const auto custom = project.workspace().editorDataPath() / "patterns" / "Custom";
    std::filesystem::create_directories(custom);

    auto writePattern = [&custom](const std::string& fileName, const std::string& name,
        std::optional<geck::pattern::PatternOrigin> origin) {
        geck::pattern::Pattern stamp;
        stamp.name = name;
        stamp.origin = std::move(origin);
        geck::pattern::PatternVariant variant;
        variant.anchorHex = 0;
        stamp.variants.push_back(variant);
        write(custom / fileName, geck::pattern::PatternSerializer::serialize(stamp).toStdString());
    };
    writePattern("compatible.json", "compatible",
        geck::pattern::PatternOrigin{ "sonora", "fission-sonora", {}, {} });
    writePattern("foreign.json", "foreign",
        geck::pattern::PatternOrigin{ "fallout2", "fallout2", {}, {} });
    writePattern("unverified.json", "unverified", std::nullopt);
    geck::pattern::Pattern missingResourceStamp;
    missingResourceStamp.name = "missing-resource";
    missingResourceStamp.origin = geck::pattern::PatternOrigin{ "sonora", "fission-sonora", {}, {} };
    geck::pattern::PatternVariant missingResourceVariant;
    missingResourceVariant.objects.push_back({ 0, 0, 1, 0x030006B1u, 0, 0 });
    missingResourceStamp.variants.push_back(std::move(missingResourceVariant));
    write(custom / "missing-resource.json", geck::pattern::PatternSerializer::serialize(missingResourceStamp).toStdString());

    geck::resource::GameResources resources;
    geck::PatternBrowserDialog dialog(resources);
    REQUIRE(dialog.setProjectContext(project));
    dialog.show();

    auto* tree = dialog.findChild<QTreeView*>("projectPatternsTree");
    REQUIRE(tree != nullptr);
    auto* grid = dialog.findChild<QListWidget*>();
    REQUIRE(grid != nullptr);
    const QString customPath = QString::fromStdString(custom.string());
    QTRY_VERIFY(folderIndex(tree, customPath).isValid());
    tree->setCurrentIndex(folderIndex(tree, customPath));
    QTRY_COMPARE(grid->count(), 4);

    const auto itemNamed = [grid](const QString& name) -> QListWidgetItem* {
        for (int i = 0; i < grid->count(); ++i) {
            if (grid->item(i)->text() == name) return grid->item(i);
        }
        return nullptr;
    };
    const auto* compatible = itemNamed(QStringLiteral("compatible"));
    const auto* foreign = itemNamed(QStringLiteral("foreign"));
    const auto* unverified = itemNamed(QStringLiteral("unverified"));
    const auto* missingResource = itemNamed(QStringLiteral("missing-resource"));
    REQUIRE(compatible != nullptr);
    REQUIRE(foreign != nullptr);
    REQUIRE(unverified != nullptr);
    REQUIRE(missingResource != nullptr);
    CHECK(compatible->toolTip().isEmpty());
    CHECK(foreign->toolTip().contains("not FISSION - Fallout Sonora"));
    CHECK(unverified->toolTip().contains("no source-game metadata"));
    CHECK(missingResource->toolTip().contains("unavailable"));

    geck::project::ProjectDescriptor dependencyDescriptor = project.descriptor();
    dependencyDescriptor.dependencies = { "SharedAssets" };
    geck::pattern::Pattern dependencyStamp;
    dependencyStamp.origin = geck::pattern::PatternOrigin{
        "sonora", "fission-sonora", "b782c0a7-2649-4a15-b6e1-bb1e8cc47a21", "SharedAssets"
    };
    CHECK(geck::pattern::checkProjectPatternCompatibility(dependencyStamp, dependencyDescriptor).compatible());

    geck::pattern::Pattern otherWorkspaceStamp;
    otherWorkspaceStamp.origin = geck::pattern::PatternOrigin{
        "sonora", "fission-sonora", "b782c0a7-2649-4a15-b6e1-bb1e8cc47a22", "SonoraPatternTest"
    };
    CHECK(geck::pattern::checkProjectPatternCompatibility(otherWorkspaceStamp, project.descriptor()).status
        == geck::pattern::ProjectPatternCompatibilityStatus::MissingProjectDependency);
}

TEST_CASE("Pattern thumbnails skip unavailable object art without warning", "[qt][pattern][thumbnail]") {
    auto sink = std::make_shared<CapturedPatternLogSink>();
    PatternLoggerSinkScope loggerScope(sink);

    geck::resource::GameResources resources;
    geck::HexagonGrid hexgrid;
    geck::pattern::Pattern pattern;
    geck::pattern::PatternVariant variant;
    // A vanilla WALL FID whose art list is absent from this deliberately empty resource set.
    variant.objects.push_back({ 0, 0, 0, 0x030006B1u, 0, 0 });
    pattern.variants.push_back(std::move(variant));

    const QPixmap thumbnail = geck::pattern::PatternThumbnail::forPattern(
        pattern, QString(), resources, hexgrid, 96);

    CHECK(thumbnail.isNull());
    CHECK(sink->messages.empty());
}

TEST_CASE("Pattern thumbnail cache is isolated by the mounted game resources", "[qt][pattern][thumbnail][othergames]") {
    QTemporaryDir temp;
    REQUIRE(temp.isValid());
    const std::filesystem::path root(temp.path().toStdU16String());
    const auto gameWithArt = root / "game-with-art";
    std::filesystem::create_directories(gameWithArt / "art" / "walls");
    std::filesystem::copy_file(geck::test::dataPath("color.pal"), gameWithArt / "color.pal");
    std::filesystem::copy_file(geck::test::dataPath("flower.frm"),
        gameWithArt / "art" / "walls" / "wall.frm");
    write(gameWithArt / "art" / "walls" / "walls.lst", "wall.frm\r\n");

    const auto stampPath = root / "shared-stamp.json";
    write(stampPath, "same stamp source for both resource sets");

    geck::resource::GameResources resourcesWithArt;
    resourcesWithArt.files().addDataPath(gameWithArt);
    geck::resource::GameResources resourcesWithoutArt;
    geck::HexagonGrid hexgrid;

    geck::pattern::Pattern pattern;
    geck::pattern::PatternVariant variant;
    // WALL index zero resolves to the fixture FRM in the first game only.
    variant.objects.push_back({ 0, 0, 0, 0x03000000u, 0, 0 });
    pattern.variants.push_back(std::move(variant));

    QPixmapCache::clear();
    const QPixmap firstGameThumbnail = geck::pattern::PatternThumbnail::forPattern(
        pattern, QString::fromStdString(stampPath.string()), resourcesWithArt, hexgrid, 96);
    REQUIRE_FALSE(firstGameThumbnail.isNull());

    // The stamp path and file are unchanged. The second game's resource set has no wall art,
    // so it must not reuse a thumbnail rendered with the first game's resources.
    const QPixmap secondGameThumbnail = geck::pattern::PatternThumbnail::forPattern(
        pattern, QString::fromStdString(stampPath.string()), resourcesWithoutArt, hexgrid, 96);
    CHECK(secondGameThumbnail.isNull());
}

TEST_CASE("The Pattern Library lists the stamps that came with gecko under the user's own", "[qt][othergames]") {
    const QString bundled = geck::pattern::PatternLibrary::bundledDir();
    if (bundled.isEmpty()) {
        SKIP("no stamps beside this test program");
    }
    geck::resource::GameResources resources;
    geck::PatternBrowserDialog dialog(resources);
    auto* tree = dialog.findChild<QTreeView*>("bundledStampsTree");
    REQUIRE(tree != nullptr);
    auto* model = folderModel(tree);
    REQUIRE(model != nullptr);
    auto* order = qobject_cast<QSortFilterProxyModel*>(tree->model());
    CHECK(QFileInfo(model->filePath(order->mapToSource(tree->rootIndex()))).canonicalFilePath() == bundled);
    CHECK(model->isReadOnly());
    CHECK(QDir(bundled).exists("Fallout 2"));
}

TEST_CASE("The Pattern Library draws another game's stamps with its data and says it converts them", "[qt][othergames]") {
    const QString bundled = geck::pattern::PatternLibrary::bundledDir();
    if (bundled.isEmpty() || !QDir(bundled).exists("Sonora/Buildings/Adobe")) {
        SKIP("no stamps beside this test program");
    }
    geck::resource::GameResources own;
    geck::resource::GameResources sonora;
    QStringList asked;
    geck::PatternBrowserDialog dialog(own);
    dialog.setOtherGames(
        []() {
            return std::map<QString, geck::PatternBrowserDialog::StampGame>{
                { "Sonora", { "sonora", "Fallout: Sonora", true, {} } },
                { "Olympus", { "olympus", "Olympus 2207", false, "left out here" } },
            };
        },
        [&asked, &sonora](const QString& id, const QString&) -> geck::resource::GameResources* {
            asked << id;
            return &sonora;
        });
    dialog.show();
    auto* tree = dialog.findChild<QTreeView*>("bundledStampsTree");
    REQUIRE(tree != nullptr);
    auto* grid = dialog.findChild<QListWidget*>();
    REQUIRE(grid != nullptr);
    const auto note = [&dialog]() {
        for (auto* label : dialog.findChildren<QLabel*>()) {
            if (!label->isHidden() && label->text().startsWith("Stamps from")) { // shown, even once accepted
                return label->text();
            }
        }
        return QString();
    };

    revealFolder(tree, bundled, "Sonora/Buildings/Adobe");
    CHECK(asked == QStringList{ "sonora" });
    CHECK(note().contains("Fallout: Sonora"));
    CHECK(note().contains("Custom > From Fallout Sonora")); // the folder stamp-convert writes
    REQUIRE(grid->count() > 0);
    Q_EMIT grid->itemActivated(grid->item(0));
    CHECK(dialog.selectedGameId() == "sonora");
    CHECK(dialog.selectedPath().endsWith(".json"));
    CHECK(dialog.selectedPattern().has_value());

    revealFolder(tree, bundled, "Olympus");
    CHECK(asked == QStringList{ "sonora" }); // a game that isn't set up is never loaded
    CHECK(note().contains("left out here"));

    revealFolder(tree, bundled, "Fallout 2/Buildings/Adobe");
    CHECK(note().isEmpty()); // the map's own numbers: nothing to convert
    REQUIRE(grid->count() > 0);
    Q_EMIT grid->itemActivated(grid->item(0));
    CHECK(dialog.selectedGameId().isEmpty());
}

TEST_CASE("A Pattern Library folder shows its folders as tiles that open them", "[qt][othergames]") {
    const QString bundled = geck::pattern::PatternLibrary::bundledDir();
    if (bundled.isEmpty() || !QDir(bundled).exists("Fallout 2/Buildings/Adobe")) {
        SKIP("no stamps beside this test program");
    }
    geck::resource::GameResources resources;
    geck::PatternBrowserDialog dialog(resources);
    dialog.show();
    auto* tree = dialog.findChild<QTreeView*>("bundledStampsTree");
    REQUIRE(tree != nullptr);
    auto* grid = dialog.findChild<QListWidget*>();
    REQUIRE(grid != nullptr);

    // A game's folder holds folders, not stamps: they are its tiles, not an empty grid.
    revealFolder(tree, bundled, "Fallout 2");
    CHECK(gridNames(grid).contains("Buildings"));
    CHECK(gridNames(grid).contains("Ruins"));
    REQUIRE(activateTile(grid, "Buildings"));
    CHECK(currentFolderName(tree) == "Buildings"); // the tree follows
    CHECK_FALSE(dialog.selectedPattern().has_value()); // a folder opens; nothing is picked
    REQUIRE(activateTile(grid, "Adobe"));
    CHECK(currentFolderName(tree) == "Adobe");
    REQUIRE(grid->count() > 0);
    Q_EMIT grid->itemActivated(grid->item(0)); // a leaf folder: its first tile is a stamp
    CHECK(dialog.selectedPattern().has_value());
    CHECK(dialog.selectedGameId().isEmpty());
}

TEST_CASE("Without the mod tools another game's stamps are not passed off as the map's own", "[qt][othergames]") {
    const QString bundled = geck::pattern::PatternLibrary::bundledDir();
    if (bundled.isEmpty() || !QDir(bundled).exists("Sonora/Buildings/Adobe")) {
        SKIP("no stamps beside this test program");
    }
    geck::resource::GameResources resources;
    geck::PatternBrowserDialog dialog(resources);
    SECTION("no mod tools at all") {
    }
    SECTION("mod tools that give no answer (Python isn't there to run them)") {
        dialog.setOtherGames([]() { return std::map<QString, geck::PatternBrowserDialog::StampGame>{}; },
            [](const QString&, const QString&) -> geck::resource::GameResources* { return nullptr; });
    }
    dialog.show();
    auto* tree = dialog.findChild<QTreeView*>("bundledStampsTree");
    REQUIRE(tree != nullptr);
    auto* grid = dialog.findChild<QListWidget*>();
    REQUIRE(grid != nullptr);

    revealFolder(tree, bundled, "Sonora/Buildings/Adobe");
    CHECK(gameNote(dialog).contains("Sonora"));
    CHECK(gameNote(dialog).contains("map workflow"));
    REQUIRE(grid->count() > 0);
    CHECK(grid->item(0)->icon().isNull()); // listed by name: no picture made of the wrong pieces

    revealFolder(tree, bundled, "Fallout 2/Buildings/Adobe");
    CHECK(gameNote(dialog).isEmpty()); // the map's own numbers

    revealFolder(tree, bundled, "HogLord Props");
    CHECK(gameNote(dialog).isEmpty());
}

TEST_CASE("The mod tools' missing Python packages are read from their answer", "[qt][othergames]") {
    geck::ModToolResult listed;
    listed.json = QJsonObject{ { "ok", false }, { "missing", QJsonArray{ "numpy", "scipy" } }, { "python_path", "C:/Py/python.exe" } };
    CHECK(geck::ModToolsRunner::missingPackages(listed) == QStringList{ "numpy", "scipy" });

    // Python stopped on an import before the tools could answer: the package is in the error text.
    const geck::ModToolResult bare = geck::ModToolsRunner::parseOutput(1, QByteArray(),
        "Traceback (most recent call last):\n  File \"x.py\", line 1\nModuleNotFoundError: No module named 'PIL'\n");
    CHECK(geck::ModToolsRunner::missingPackages(bare) == QStringList{ "pillow" });

    const geck::ModToolResult opencv = geck::ModToolsRunner::parseOutput(1, QByteArray(),
        "ModuleNotFoundError: No module named 'cv2'\n");
    CHECK(geck::ModToolsRunner::missingPackages(opencv) == QStringList{ "opencv-python-headless" });

    const geck::ModToolResult other = geck::ModToolsRunner::parseOutput(1, QByteArray(),
        "ModuleNotFoundError: No module named 'yaml'\n");
    CHECK(geck::ModToolsRunner::missingPackages(other).isEmpty()); // not one the tools need: not offered

    geck::ModToolResult fine;
    fine.ok = true;
    fine.json = QJsonObject{ { "ok", true } };
    CHECK(geck::ModToolsRunner::missingPackages(fine).isEmpty());
}

TEST_CASE("A tools answer of missing packages comes back as it is when no one can be asked", "[qt][othergames]") {
    QTemporaryDir root;
    REQUIRE(root.isValid());
    const std::filesystem::path tools = std::filesystem::path(root.path().toStdU16String()) / "tools";
    write(tools / "gecko_assets.py",
        "import json, sys\n"
        "print(json.dumps({'ok': False, 'missing': ['numpy'], 'python_path': sys.executable,"
        " 'error': 'no numpy'}))\n");
    geck::ModToolsRunner runner(std::filesystem::path(root.path().toStdU16String()), "python");
    const geck::ModToolResult result = runner.runAndWait({ "info" }, 60000);
    if (result.json.isEmpty()) {
        SKIP("no python on this machine's PATH: " + result.error.toStdString());
    }
    CHECK_FALSE(result.ok); // off screen nobody can answer the offer, so nothing is installed or re-run
    CHECK(geck::ModToolsRunner::missingPackages(result) == QStringList{ "numpy" });
}

TEST_CASE("A tools answer of a missing working copy comes back as it is when no one can be asked", "[qt][othergames]") {
    QTemporaryDir root;
    REQUIRE(root.isValid());
    const std::filesystem::path kit(root.path().toStdU16String());
    write(kit / "setup.py", "raise SystemExit('not to be run off screen')\n");
    write(kit / "tools" / "gecko_assets.py",
        "import json, os\n"
        "kit = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))\n"
        "print(json.dumps({'ok': False, 'needs_base': True, 'base': os.path.join(kit, 'base'),"
        " 'fallout2': '', 'setup': os.path.join(kit, 'setup.py'), 'error': 'no working copy'}))\n");
    geck::ModToolsRunner runner(kit, "python");
    const geck::ModToolResult result = runner.runAndWait({ "port", "sonora", "0x02000001" }, 60000);
    if (result.json.isEmpty()) {
        SKIP("no python on this machine's PATH: " + result.error.toStdString());
    }
    CHECK_FALSE(result.ok);
    CHECK(result.json.value("needs_base").toBool());
    CHECK_FALSE(std::filesystem::exists(kit / "base")); // nothing was made without anyone saying so
}

TEST_CASE("Browse Maps offers the other games, and only looks at their maps", "[qt][othergames]") {
    geck::resource::GameResources resources;
    const QList<geck::MapBrowserDialog::Game> others{ { "sonora", "Fallout: Sonora" }, { "et_tu", "Fallout Et Tu" } };

    geck::MapBrowserDialog own(resources);
    own.setGames(others, QString());
    auto* combo = own.findChild<QComboBox*>("mapBrowserGame");
    REQUIRE(combo != nullptr);
    CHECK(combo->count() == 3); // the game being edited, then the others
    CHECK(combo->currentIndex() == 0);
    CHECK_FALSE(combo->parentWidget()->isHidden());
    combo->setCurrentIndex(2);
    CHECK(own.result() == geck::MapBrowserDialog::SwitchGame); // the browser is opened again on it
    CHECK(own.requestedGame() == "et_tu");

    geck::MapBrowserDialog sonora(resources);
    sonora.setGames(others, "sonora");
    CHECK(sonora.windowTitle().contains("Fallout: Sonora"));
    auto* buttons = sonora.findChild<QDialogButtonBox*>();
    REQUIRE(buttons != nullptr);
    CHECK_FALSE(buttons->button(QDialogButtonBox::Open)->isEnabled()); // its numbers aren't this game's
    bool said = false;
    for (auto* label : sonora.findChildren<QLabel*>()) {
        said = said || (!label->isHidden() && label->text().contains("can't be opened here"));
    }
    CHECK(said);

    geck::MapBrowserDialog alone(resources);
    alone.setGames({}, QString());
    auto* none = alone.findChild<QComboBox*>("mapBrowserGame");
    REQUIRE(none != nullptr);
    CHECK(none->parentWidget()->isHidden()); // no other games: no Game list
}

TEST_CASE("Someone with no stamps of their own opens the Pattern Library on Fallout 2's", "[qt][othergames]") {
    const QString bundled = geck::pattern::PatternLibrary::bundledDir();
    if (bundled.isEmpty() || !QDir(bundled).exists("Fallout 2/Buildings")) {
        SKIP("no stamps beside this test program");
    }
    const QString own = geck::pattern::PatternLibrary::rootDir(); // the test location's, in test mode
    if (QDirIterator(own, { "*.json" }, QDir::Files, QDirIterator::Subdirectories).hasNext()) {
        SKIP("the test location already holds stamps");
    }
    geck::resource::GameResources resources;
    geck::PatternBrowserDialog dialog(resources);
    auto* tree = dialog.findChild<QTreeView*>("bundledStampsTree");
    REQUIRE(tree != nullptr);
    auto* grid = dialog.findChild<QListWidget*>();
    REQUIRE(grid != nullptr);
    CHECK(currentFolderName(tree) == "Fallout 2");
    CHECK(tree->isExpanded(tree->currentIndex()));
    CHECK(gridNames(grid).contains("Buildings"));
}

// What Apply New Art deployed is mounted on top of the game Preferences names, so a building's walls and
// the roof tiles in spare tile lines draw instead of whatever those lines held before.
TEST_CASE("gecko mounts the mod the tools deployed on top of the game", "[qt][othergames]") {
    QTemporaryDir temp;
    REQUIRE(temp.isValid());
    const std::filesystem::path dir(temp.path().toStdU16String());
    const std::filesystem::path kit = dir / "workflow";
    const std::filesystem::path game = dir / "Fallout 2";
    std::filesystem::create_directories(game);
    write(kit / "tools" / "gecko_assets.py", "\n");
    const std::vector<std::filesystem::path> paths{ game };

    // nothing deployed yet: nothing to mount
    CHECK(geck::ModToolsRunner::deployedModFolder(kit).empty());
    CHECK(geck::ModToolsRunner::withDeployedMod(paths, kit, false) == paths);

    const std::filesystem::path deployed = kit / "base" / "mods" / "foc";
    std::filesystem::create_directories(deployed);
    CHECK(geck::ModToolsRunner::deployedModFolder(kit) == deployed.lexically_normal());
    const auto mounted = geck::ModToolsRunner::withDeployedMod(paths, kit, false);
    REQUIRE(mounted.size() == 2);
    CHECK(mounted.front() == game);
    CHECK(mounted.back() == deployed.lexically_normal()); // last: it wins over the game

    // a profile that already mounts it keeps its own order, however the path is spelled
    const std::vector<std::filesystem::path> profile{ game, kit / "base" / "mods" / ".." / "mods" / "foc", dir / "maps" };
    CHECK(geck::ModToolsRunner::withDeployedMod(profile, kit, false) == profile);

    // another game being browsed: the mod's lists would replace that game's
    CHECK(geck::ModToolsRunner::withDeployedMod(paths, kit, true) == paths);
    CHECK(geck::ModToolsRunner::withDeployedMod(paths, {}, false) == paths);
}

TEST_CASE("The deployed mod is found where config.json puts the working copy", "[qt][othergames]") {
    QTemporaryDir temp;
    REQUIRE(temp.isValid());
    const std::filesystem::path dir(temp.path().toStdU16String());
    const std::filesystem::path kit = dir / "workflow";
    write(kit / "tools" / "gecko_assets.py", "\n");
    std::filesystem::create_directories(kit / "base" / "mods" / "foc"); // the default, not used once config names another

    write(kit / "config.json", R"({"fallout2": "", "base": "copies/fo2"})");
    CHECK(geck::ModToolsRunner::deployedModFolder(kit).empty()); // nothing deployed in the one config names
    std::filesystem::create_directories(kit / "copies" / "fo2" / "mods" / "foc");
    CHECK(geck::ModToolsRunner::deployedModFolder(kit) == (kit / "copies" / "fo2" / "mods" / "foc").lexically_normal());

    const std::filesystem::path elsewhere = dir / "Working Copy";
    std::filesystem::create_directories(elsewhere / "mods" / "foc");
    qputenv("GECKO_TEST_WORKING_COPY", QString::fromStdU16String(elsewhere.u16string()).toUtf8());
    write(kit / "config.json", R"({"base": "%GECKO_TEST_WORKING_COPY%"})");
    CHECK(geck::ModToolsRunner::deployedModFolder(kit) == (elsewhere / "mods" / "foc").lexically_normal());
    qunsetenv("GECKO_TEST_WORKING_COPY");

    write(kit / "config.json", R"({"base": ""})"); // empty: the working copy in the kit
    CHECK(geck::ModToolsRunner::deployedModFolder(kit) == (kit / "base" / "mods" / "foc").lexically_normal());
}

TEST_CASE("The tools' overlay goes on top of the deployed mod, and neither over another game", "[qt][othergames]") {
    QTemporaryDir temp;
    REQUIRE(temp.isValid());
    const std::filesystem::path dir(temp.path().toStdU16String());
    const std::filesystem::path kit = dir / "workflow";
    const std::filesystem::path game = dir / "Fallout 2";
    std::filesystem::create_directories(game);
    write(kit / "tools" / "gecko_assets.py", "\n");
    std::filesystem::create_directories(kit / "base" / "mods" / "foc");
    std::filesystem::create_directories(kit / "build" / "gecko_assets" / "overlay");
    const std::vector<std::filesystem::path> paths{ game };

    const auto all = geck::ModToolsRunner::withToolsData(paths, kit, false);
    REQUIRE(all.size() == 3);
    CHECK(all[1] == (kit / "base" / "mods" / "foc").lexically_normal());
    CHECK(all[2] == kit / "build" / "gecko_assets" / "overlay");
    CHECK(geck::ModToolsRunner::withToolsData(paths, kit, true) == paths);
    CHECK(geck::ModToolsRunner::withToolsData(paths, {}, false) == paths);
}

TEST_CASE("Settings know when a launcher has gecko open on another game", "[qt][othergames]") {
    // the launcher keeps the mod's own settings beside gecko's as settings.json.foc-live (test-mode paths here)
    const QString marker = QDir(QStandardPaths::writableLocation(QStandardPaths::ConfigLocation))
                               .filePath(QStringLiteral("gecko/settings.json.foc-live"));
    QFile::remove(marker);
    geck::Settings settings;
    CHECK_FALSE(settings.isBrowsingAnotherGame());
    QDir().mkpath(QFileInfo(marker).absolutePath());
    {
        QFile file(marker);
        REQUIRE(file.open(QIODevice::WriteOnly));
    }
    CHECK(settings.isBrowsingAnotherGame());
    QFile::remove(marker);
    CHECK_FALSE(settings.isBrowsingAnotherGame());
}

TEST_CASE("The tools run with the Python that comes with gecko unless Preferences names another", "[qt][othergames]") {
    QTemporaryDir temp;
    REQUIRE(temp.isValid());
    const std::filesystem::path dir(temp.path().toStdU16String());
    const QString release = QString::fromStdU16String((dir / "gecko").u16string());
    const QString build = QString::fromStdU16String((dir / "build").u16string());
    std::filesystem::create_directories(dir / "build");
    write(dir / "gecko" / "python" / "python.exe", "");
    const QString bundled = QDir::toNativeSeparators(QDir(release).filePath("python/python.exe"));

    CHECK(geck::ModToolsRunner::bundledPython(release) == bundled);
    CHECK(geck::ModToolsRunner::bundledPython(build).isEmpty());
    // an empty setting or a bare python: whatever PATH finds first is not wanted when gecko has its own
    CHECK(geck::ModToolsRunner::effectivePython("", release) == bundled);
    CHECK(geck::ModToolsRunner::effectivePython(" python ", release) == bundled);
    CHECK(geck::ModToolsRunner::effectivePython("Python.exe", release) == bundled);
    CHECK(geck::ModToolsRunner::effectivePython("C:\\Python313\\python.exe", release) == "C:\\Python313\\python.exe");
    CHECK(geck::ModToolsRunner::effectivePython("py", release) == "py");
    // a gecko with no Python of its own keeps PATH's
    CHECK(geck::ModToolsRunner::effectivePython("", build) == "python");
    CHECK(geck::ModToolsRunner::effectivePython("python.exe", build) == "python.exe");

    // a tool with a window of its own (the Map Maker) runs with pythonw when the Python has one beside it
    CHECK(geck::ModToolsRunner::windowedPython(bundled) == bundled); // none beside it yet
    write(dir / "gecko" / "python" / "pythonw.exe", "");
    CHECK(geck::ModToolsRunner::windowedPython(bundled) == QDir::toNativeSeparators(QDir(release).filePath("python/pythonw.exe")));
    CHECK(geck::ModToolsRunner::windowedPython("python") == "python"); // PATH's: started with no console instead
    write(dir / "gecko" / "python" / "py.exe", "");
    const QString launcher = QDir::toNativeSeparators(QDir(release).filePath("python/py.exe"));
    CHECK(geck::ModToolsRunner::windowedPython(launcher) == launcher); // only a python.exe is known to have one
}

TEST_CASE("Plain Fallout 2 tells the Restoration Project's stamps from its own", "[qt][othergames]") {
    // The Fallout 2 dats a developer copies into resources/ (gecko's CLAUDE.md) are the plain game's
    const QDir source(QStringLiteral(GECK_TEST_DATA_DIR "/../.."));
    const QString master = source.filePath("resources/master.dat");
    const QString bundled = geck::pattern::PatternLibrary::bundledDir();
    if (!QFileInfo(master).isFile() || bundled.isEmpty()) {
        SKIP("no plain Fallout 2 in resources/, or no stamps beside this test program");
    }
    geck::resource::GameResources plain;
    plain.files().addDataPath(std::filesystem::path(master.toStdU16String()));
    plain.files().addDataPath(std::filesystem::path(source.filePath("resources/critter.dat").toStdU16String()));
    REQUIRE_FALSE(geck::resource::restorationProjectMounted(plain.files().mounts()));

    // Modoc's main street as the Restoration Project restores it: pieces plain Fallout 2 doesn't have
    const auto readStamp = [&bundled](const QString& name) {
        QFile file(QDir(bundled).filePath(name));
        return file.open(QIODevice::ReadOnly) ? geck::pattern::PatternSerializer::deserialize(file.readAll())
                                              : std::nullopt;
    };
    const auto restored = readStamp("Fallout 2/Buildings/Adobe/Modoc Main Street #4.json");
    REQUIRE(restored.has_value());
    CHECK(geck::PatternBrowserDialog::missingPieces(*restored, plain) > 0);
    // a stamp made of Fallout 2's own pieces draws whole
    const auto props = readStamp("HogLord Props/adobe_a.json");
    REQUIRE(props.has_value());
    CHECK(geck::PatternBrowserDialog::missingPieces(*props, plain) == 0);

    // the Restoration Project is known by its archive among the mounts, whatever its folder
    std::vector<geck::resource::MountedSourceInfo> mounts{
        { geck::resource::MountedSourceInfo::Kind::Dat, "C:/Games/Fallout 2/master.dat", "DAT (master.dat)" },
    };
    CHECK_FALSE(geck::resource::restorationProjectMounted(mounts));
    mounts.push_back({ geck::resource::MountedSourceInfo::Kind::Dat, "C:/Games/Fallout 2/mods/RPU.DAT", "DAT (rpu.dat)" });
    CHECK(geck::resource::restorationProjectMounted(mounts));
}

TEST_CASE("A tool with a window of its own is started apart from gecko and told its command", "[qt][othergames]") {
    QTemporaryDir temp;
    REQUIRE(temp.isValid());
    const std::filesystem::path kit(temp.path().toStdU16String());
    // a stand-in for the tools: notes what it was started with, and answers like them
    write(kit / "tools" / "gecko_assets.py",
        "import json, os, sys\n"
        "kit = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))\n"
        "with open(os.path.join(kit, 'started.tmp'), 'w') as f:\n"
        "    f.write(' '.join(sys.argv[1:]) + '|' + os.getcwd())\n"
        "os.replace(os.path.join(kit, 'started.tmp'), os.path.join(kit, 'started.txt'))\n"
        "if sys.stdout is not None:\n"
        "    print(json.dumps({'ok': True}))\n");
    geck::ModToolsRunner runner(kit, "python");
    if (!runner.runAndWait({ "probe" }, 60000).ok) {
        SKIP("no python on this machine's PATH");
    }
    const std::filesystem::path started = kit / "started.txt";
    std::filesystem::remove(started);

    QString error;
    REQUIRE(runner.startWindow({ "map-maker" }, &error));
    CHECK(error.isEmpty());
    REQUIRE(QTest::qWaitFor([&]() { return std::filesystem::exists(started); }, 30000));
    QFile file(QString::fromStdU16String(started.u16string()));
    REQUIRE(file.open(QIODevice::ReadOnly));
    const QStringList said = QString::fromUtf8(file.readAll()).split('|');
    REQUIRE(said.size() == 2);
    CHECK(said[0] == "map-maker");
    CHECK(QDir(said[1]) == QDir(temp.path())); // it runs in the mod's folder, as every tool does
}

TEST_CASE("The working copy's data paths follow the game's load order, as foc.py edit sets them", "[qt][othergames]") {
    QTemporaryDir temp;
    REQUIRE(temp.isValid());
    const std::filesystem::path dir(temp.path().toStdU16String());
    const std::filesystem::path kit = dir / "workflow";
    const std::filesystem::path base = kit / "base";
    write(kit / "tools" / "gecko_assets.py", "\n");
    CHECK(geck::ModToolsRunner::workingCopyDataPaths(kit).empty()); // no working copy yet
    CHECK(geck::ModToolsRunner::workingCopyDataPaths({}).empty());

    write(base / "master.dat", "");
    write(base / "critter.dat", "");
    write(base / "PATCH001.DAT", "");
    write(base / "patch000.dat", "");
    write(base / "patch_old.dat", ""); // not one the engine loads (patch%03d.dat)
    write(base / "mods" / "rpu.dat", "");
    write(base / "mods" / "npc_armor.dat", "");
    write(base / "mods" / "mods_order.txt", "rpu.dat\r\n; a comment\r\nnot_there.dat\r\nfoc\r\n\r\nnpc_armor.dat\r\n");
    std::filesystem::create_directories(base / "mods" / "foc");

    const std::vector<std::filesystem::path> expected{
        base / "master.dat",
        base / "critter.dat",
        base / "patch000.dat",
        base / "PATCH001.DAT",
        base / "mods" / "rpu.dat",
        base / "mods" / "npc_armor.dat",
        base,
        base / "mods" / "foc",
    };
    std::vector<std::filesystem::path> normal;
    for (const auto& path : expected) {
        normal.push_back(path.lexically_normal());
    }
    CHECK(geck::ModToolsRunner::workingCopyDataPaths(kit) == normal);

    // the working copy config.json names, relative to the kit
    const std::filesystem::path other = kit / "copies" / "fo2";
    write(other / "master.dat", "");
    write(kit / "config.json", R"({"base": "copies/fo2"})");
    const std::vector<std::filesystem::path> named{ (other / "master.dat").lexically_normal(), other.lexically_normal() };
    CHECK(geck::ModToolsRunner::workingCopyDataPaths(kit) == named);
}

TEST_CASE("Object palette combines target and project prototypes and identifies project ownership", "[qt][palette][project]") {
    QTemporaryDir temp;
    REQUIRE(temp.isValid());
    const std::filesystem::path root(temp.path().toStdU16String());
    const auto target = makeGame(root / "target");
    const auto project = root / "project";

    // The project overrides one target PRO, adds another, and inherits a target PRO unchanged.
    std::filesystem::create_directories(project / "proto" / "items");
    std::filesystem::copy_file(geck::test::dataPath("color.pal"), project / "color.pal");
    std::filesystem::copy_file(geck::test::dataPath("test_item_drug_radx.pro"),
        target / "proto" / "items" / "00000002.pro");
    std::filesystem::copy_file(geck::test::dataPath("test_item_drug_radx.pro"),
        project / "proto" / "items" / "00000001.pro");
    std::filesystem::copy_file(geck::test::dataPath("test_item_drug_radx.pro"),
        project / "proto" / "items" / "project_item.pro");
    write(target / "proto" / "items" / "items.lst", "00000001.pro\r\n00000002.pro\r\n");
    write(project / "proto" / "items" / "items.lst",
        "00000001.pro\r\n00000002.pro\r\nproject_item.pro\r\n");

    geck::resource::GameResources resources;
    resources.files().addDataPath(target);
    resources.files().addDataPath(project);

    geck::ObjectPalettePanel palette(resources);
    palette.setProjectContext(project, {});
    palette.loadObjects();

    auto* picker = palette.findChild<QComboBox*>("sourceScopePicker");
    REQUIRE(picker != nullptr);
    REQUIRE(picker->count() == 3);
    CHECK(picker->itemText(0) == "All Mounted Resources");
    CHECK(picker->itemText(1) == "Project");
    CHECK(picker->itemText(2) == "Target & Dependencies");

    const auto* overridden = palette.getObjectInfo(0, geck::ObjectCategory::ITEMS);
    REQUIRE(overridden != nullptr);
    CHECK(overridden->proFileName == "00000001.pro");
    CHECK(overridden->projectOwned);
    const auto sourcePathMatches = [](const QString& reportedPath, const std::filesystem::path& expectedPath) {
        std::error_code error;
        return std::filesystem::equivalent(std::filesystem::path(reportedPath.toStdString()), expectedPath, error);
    };
    CHECK(sourcePathMatches(overridden->sourcePath, project / "proto" / "items" / "00000001.pro"));

    const auto* inherited = palette.getObjectInfo(1, geck::ObjectCategory::ITEMS);
    REQUIRE(inherited != nullptr);
    CHECK(inherited->proFileName == "00000002.pro");
    CHECK_FALSE(inherited->projectOwned);
    CHECK(sourcePathMatches(inherited->sourcePath, target / "proto" / "items" / "00000002.pro"));

    const auto* added = palette.getObjectInfo(2, geck::ObjectCategory::ITEMS);
    REQUIRE(added != nullptr);
    CHECK(added->proFileName == "project_item.pro");
    CHECK(added->projectOwned);

    auto* model = palette.findChild<geck::ui::PaletteModel*>("objectPaletteModel");
    REQUIRE(model != nullptr);
    CHECK(model->data(model->index(0, 0), Qt::DisplayRole).toString().startsWith("* "));
    CHECK_FALSE(model->data(model->index(1, 0), Qt::DisplayRole).toString().startsWith("* "));
    CHECK(model->data(model->index(2, 0), Qt::DisplayRole).toString().startsWith("* "));
    CHECK(model->data(model->index(0, 0), Qt::ToolTipRole).toString().contains("Source:"));

    picker->setCurrentIndex(picker->findData(QStringLiteral("project")));
    REQUIRE(palette.getObjectInfo(0, geck::ObjectCategory::ITEMS) != nullptr);
    CHECK(palette.getObjectInfo(0, geck::ObjectCategory::ITEMS)->projectOwned);
    CHECK(palette.getObjectInfo(1, geck::ObjectCategory::ITEMS)->projectOwned);
    CHECK(palette.getObjectInfo(2, geck::ObjectCategory::ITEMS) == nullptr);

    picker->setCurrentIndex(picker->findData(QStringLiteral("target")));
    REQUIRE(palette.getObjectInfo(0, geck::ObjectCategory::ITEMS) != nullptr);
    CHECK_FALSE(palette.getObjectInfo(0, geck::ObjectCategory::ITEMS)->projectOwned);
    CHECK_FALSE(palette.getObjectInfo(1, geck::ObjectCategory::ITEMS)->projectOwned);
    CHECK(palette.getObjectInfo(2, geck::ObjectCategory::ITEMS) == nullptr);
}

TEST_CASE("Object palette reads external source prototypes from an isolated multi-layer source", "[qt][palette][external-source]") {
    QTemporaryDir temp;
    REQUIRE(temp.isValid());
    const std::filesystem::path root(temp.path().toStdU16String());
    const auto target = makeGame(root / "target");
    const auto sonora = root / "sonora";
    std::filesystem::create_directories(sonora / "master" / "proto" / "critters");
    std::filesystem::create_directories(sonora / "master" / "art" / "critters");
    std::filesystem::create_directories(sonora / "critter" / "art" / "critters");
    std::filesystem::create_directories(sonora / "data" / "proto" / "ITEMS");
    std::filesystem::copy_file(geck::test::dataPath("color.pal"), sonora / "master" / "color.pal");
    std::filesystem::copy_file(geck::test::dataPath("test_item_drug_radx.pro"),
        sonora / "data" / "proto" / "ITEMS" / "00000001.pro");
    write(sonora / "data" / "proto" / "ITEMS" / "items.lst", "00000001.pro\r\n");

    // The critter PRO and its category list live in the extracted master layer,
    // while its animation FRM lives in the separate critter layer.
    const auto critterProtoPath = sonora / "master" / "proto" / "critters" / "sonora_critter.pro";
    geck::Pro critterProto(critterProtoPath);
    critterProto.header.PID = static_cast<int32_t>(geck::Pro::makePid(geck::Pro::OBJECT_TYPE::CRITTER, 1));
    critterProto.header.message_id = 1234;
    critterProto.header.FID = static_cast<int32_t>(0x01000000u);
    critterProto.critterData.headFID = 0xFFFFFFFFu;
    {
        geck::ProWriter writer;
        writer.openFile(critterProtoPath);
        REQUIRE(writer.write(critterProto));
    }
    write(sonora / "master" / "proto" / "critters" / "critters.lst", "sonora_critter.pro\r\n");
    write(sonora / "master" / "art" / "critters" / "critters.lst", "sonora_critter\r\n");
    std::filesystem::copy_file(geck::test::dataPath("flower.frm"),
        sonora / "critter" / "art" / "critters" / "sonora_critteraa.frm");

    geck::resource::GameResources targetResources;
    targetResources.files().addDataPath(target);
    geck::resource::ExternalResourceSourceManager sources;
    std::string mountError;
    const auto mounted = sources.mount(sonora, "source-sonora", "Sonora", &mountError);
    REQUIRE(mounted.has_value());
    CHECK(mountError.empty());
    REQUIRE(mounted->layers.size() == 3);

    geck::ObjectPalettePanel palette(targetResources);
    palette.setExternalResourceSourceManager(&sources);
    palette.loadObjects();

    const auto findObject = [&palette](const QString& name, int occurrence) -> const geck::ObjectInfo* {
        for (int index = 0; index < 1000; ++index) {
            const auto* info = palette.getObjectInfo(index, geck::ObjectCategory::ITEMS);
            if (info == nullptr) {
                break;
            }
            if (info->proFileName == name) {
                if (occurrence-- == 0) {
                    return info;
                }
            }
        }
        return nullptr;
    };

    const auto* targetObject = findObject(QStringLiteral("00000001.pro"), 0);
    REQUIRE(targetObject != nullptr);
    CHECK_FALSE(targetObject->requiresProjectAdoption);
    CHECK(targetObject->resources != mounted->resources);

    const auto* sonoraObject = findObject(QStringLiteral("00000001.pro"), 1);
    REQUIRE(sonoraObject != nullptr);
    CHECK(sonoraObject->externalReference);
    CHECK(sonoraObject->requiresProjectAdoption);
    CHECK(sonoraObject->externalSourceId == "source-sonora");
    CHECK(sonoraObject->externalSourceName == QStringLiteral("Sonora"));
    CHECK(sonoraObject->resources == mounted->resources);

    auto* model = palette.findChild<geck::ui::PaletteModel*>("objectPaletteModel");
    REQUIRE(model != nullptr);
    CHECK_FALSE(model->data(model->index(0, 0), Qt::DisplayRole).toString().startsWith(QStringLiteral("* ")));
    CHECK(model->data(model->index(1, 0), Qt::DisplayRole).toString().startsWith(QStringLiteral("[Sonora] ")));

    // Critters must remain available in the same source at the same time as ordinary
    // objects. Their PRO/LST are in master; the FID's FRM is in critter.dat/the
    // extracted critter layer. Resolving that artwork proves both layers share one
    // private source resolver rather than being merged into the active target.
    auto* tabs = palette.findChild<QTabWidget*>();
    REQUIRE(tabs != nullptr);
    tabs->setCurrentIndex(static_cast<int>(geck::ObjectCategory::CRITTERS));
    const auto* sonoraCritter = palette.getObjectInfo(0, geck::ObjectCategory::CRITTERS);
    REQUIRE(sonoraCritter != nullptr);
    CHECK(sonoraCritter->proFileName == QStringLiteral("sonora_critter.pro"));
    CHECK(sonoraCritter->externalReference);
    CHECK(sonoraCritter->resources == mounted->resources);
    CHECK(sonoraCritter->frmPath == QStringLiteral("art/critters/sonora_critteraa.frm"));
    CHECK(mounted->resources->files().readRawBytes(sonoraCritter->frmPath.toStdString()).has_value());

    auto* scope = palette.findChild<QComboBox*>("sourceScopePicker");
    REQUIRE(scope != nullptr);
    // Scope changes clear the lazily loaded category lists and reload only the
    // currently selected tab. Return to Items before checking target Items.
    tabs->setCurrentIndex(static_cast<int>(geck::ObjectCategory::ITEMS));
    scope->setCurrentIndex(scope->findData(QStringLiteral("target")));
    CHECK(findObject(QStringLiteral("00000001.pro"), 0) != nullptr);
    CHECK(findObject(QStringLiteral("00000001.pro"), 1) == nullptr);
}

TEST_CASE("Make Tiles from Picture asks the tools for what its settings say", "[qt][othergames]") {
    QTemporaryDir tmp;
    REQUIRE(tmp.isValid());
    const QString picture = QDir(tmp.path()).filePath("dirt.png");
    QImage image(64, 48, QImage::Format_RGB32);
    image.fill(QColor(150, 120, 80));
    REQUIRE(image.save(picture));

    geck::ModToolsRunner runner(std::filesystem::path(tmp.path().toStdU16String()), "python");
    geck::MakeTilesDialog dialog(&runner);
    dialog.loadPicture(picture);
    CHECK(dialog.tileArguments() == QStringList{ picture, "--block", "2", "--rotate", "0", "--stamp", "dirt" });

    // the turn is typed in degrees, any of them, a minus number to the left; the arrows step 15
    auto* turn = dialog.findChild<QSpinBox*>("turnSpin");
    REQUIRE(turn != nullptr);
    turn->selectAll();
    QTest::keyClicks(turn, "37");
    CHECK(dialog.tileArguments().mid(3, 2) == QStringList{ "--rotate", "37" });
    turn->setValue(-45);
    CHECK(dialog.tileArguments().mid(3, 2) == QStringList{ "--rotate", "-45" });
    turn->stepUp();
    CHECK(turn->value() == -30);

    dialog.findChild<QComboBox*>("blockCombo")->setCurrentIndex(0);
    dialog.findChild<QComboBox*>("layerCombo")->setCurrentIndex(1);
    turn->setValue(270);
    dialog.findChild<QCheckBox*>("repeatCheck")->setChecked(true);
    dialog.findChild<QCheckBox*>("evenCheck")->setChecked(true);
    dialog.findChild<QCheckBox*>("falloutColoursCheck")->setChecked(false);
    dialog.findChild<QLineEdit*>("prefixEdit")->setText("dirt");
    dialog.findChild<QLineEdit*>("stampEdit")->clear();
    CHECK(dialog.tileArguments()
        == QStringList{ picture, "--block", "1", "--rotate", "270", "--roof", "--repeat-edges", "--even-light",
            "--own-colours", "--prefix", "dirt" });
    CHECK(dialog.tilesMade() == 0);
}
