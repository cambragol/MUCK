#include <catch2/catch_test_macros.hpp>

#include <QAbstractItemModel>
#include <QCheckBox>
#include <QCoreApplication>
#include <QSettings>
#include <QElapsedTimer>
#include <QLabel>
#include <QTreeView>
#include <QComboBox>
#include <QPushButton>
#include <QTemporaryDir>
#include <QFileInfo>
#include <QFile>
#include <QDir>
#include <QMenu>

#include "resource/GameResources.h"
#include "resource/ExternalResourceSourceManager.h"
#include "support/Fixtures.h"
#include "ui/Settings.h"
#include "ui/panels/FileBrowserPanel.h"

using namespace geck;

namespace {

// Depth-first search of a tree model for an exact display string in `column`.
bool modelContains(const QAbstractItemModel* model, int column, const QString& needle,
    const QModelIndex& parent = QModelIndex()) {
    for (int row = 0; row < model->rowCount(parent); ++row) {
        const QModelIndex nameIndex = model->index(row, 0, parent);
        const QModelIndex index = model->index(row, column, parent);
        if (index.isValid() && index.data().toString() == needle) {
            return true;
        }
        if (modelContains(model, column, needle, nameIndex)) {
            return true;
        }
    }
    return false;
}

QModelIndex findFileIndex(const QAbstractItemModel* model, const QString& needle,
    const QModelIndex& parent = QModelIndex()) {
    for (int row = 0; row < model->rowCount(parent); ++row) {
        const QModelIndex nameIndex = model->index(row, 0, parent);
        if (nameIndex.data().toString() == needle) {
            return nameIndex;
        }
        const QModelIndex nested = findFileIndex(model, needle, nameIndex);
        if (nested.isValid()) {
            return nested;
        }
    }
    return {};
}

// The population is asynchronous (loader worker thread, then the chunked tree build);
// completion is observable through the status label's "N files loaded" text.
bool waitForPopulation(FileBrowserPanel& panel, int timeoutMs) {
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < timeoutMs) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
        for (const auto* label : panel.findChildren<QLabel*>()) {
            if (label->text().contains(QStringLiteral("files loaded"))) {
                return true;
            }
        }
    }
    return false;
}

} // namespace

TEST_CASE("FileBrowserPanel populates the tree with worker-computed metadata", "[qt][filebrowser]") {
    auto resources = std::make_shared<resource::GameResources>();
    resources->files().addDataPath(geck::test::dataPath("f2_res.dat"));
    resources->files().addDataPath(geck::test::dataDir()); // loose files, incl. a .pro fixture
    auto settings = std::make_shared<Settings>();

    FileBrowserPanel panel(resources, settings);
    // Treat the loose fixture directory as the active project so the project-only
    // filter can be verified independently of DAT archive filtering.
    panel.setProjectContext(geck::test::dataDir(), {});
    QCheckBox* projectOnly = nullptr;
    for (auto* box : panel.findChildren<QCheckBox*>()) {
        if (box->text().startsWith(QStringLiteral("Only show files owned"))) {
            projectOnly = box;
        }
    }
    REQUIRE(projectOnly != nullptr);
    const QVariant rememberedProjectOnly = QSettings().value("fileBrowser/projectOnly");
    projectOnly->setChecked(false);

    panel.loadFiles();
    REQUIRE(waitForPopulation(panel, 15000));

    auto* tree = panel.findChild<QTreeView*>();
    REQUIRE(tree != nullptr);
    const QAbstractItemModel* model = tree->model();
    REQUIRE(model->rowCount() > 0);

    // A known fixture entry appears with the metadata the worker computed off-thread:
    // its file name, its ".frm" type column, and the DAT source label.
    CHECK(modelContains(model, 0, QStringLiteral("hr_alltlk.frm")));
    CHECK(modelContains(model, 1, QStringLiteral(".frm")));
    CHECK(modelContains(model, 2, QStringLiteral("DAT (f2_res.dat)")));

    // PRO names resolve in the worker's second pass and land in the tree afterwards —
    // either via the cache at row insertion or as a live column update. The fixture tree
    // carries no pro_item.msg, so the resolved value is the explicit "MSG not found"
    // (never silently blank), which is exactly what proves the pipeline delivered.
    QElapsedTimer timer;
    timer.start();
    bool proNameArrived = false;
    while (timer.elapsed() < 15000 && !proNameArrived) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
        proNameArrived = modelContains(model, 4, QStringLiteral("MSG not found"));
    }
    CHECK(proNameArrived);
    CHECK(modelContains(model, 0, QStringLiteral("test_item_drug_radx.pro")));

    // Project-only mode keeps the files supplied by the configured project root
    // and hides resources supplied by the target game's DAT archive.
    projectOnly->setChecked(true);
    REQUIRE(waitForPopulation(panel, 15000));
    const QAbstractItemModel* projectModel = tree->model();
    CHECK_FALSE(modelContains(projectModel, 0, QStringLiteral("hr_alltlk.frm")));
    CHECK(modelContains(projectModel, 0, QStringLiteral("test_item_drug_radx.pro")));

    if (rememberedProjectOnly.isValid()) {
        QSettings().setValue("fileBrowser/projectOnly", rememberedProjectOnly);
    } else {
        QSettings().remove("fileBrowser/projectOnly");
    }

}


TEST_CASE("FileBrowserPanel imports mounted reference resources into the project", "[qt][filebrowser]") {
    const QVariant rememberedProjectOnly = QSettings().value("fileBrowser/projectOnly");
    QSettings().setValue("fileBrowser/projectOnly", false);

    auto resources = std::make_shared<resource::GameResources>();
    resources->files().addDataPath(geck::test::dataPath("f2_res.dat"));
    auto settings = std::make_shared<Settings>();
    QTemporaryDir projectDirectory;
    REQUIRE(projectDirectory.isValid());
    resources->files().addDataPath(projectDirectory.path().toStdString());

    FileBrowserPanel panel(resources, settings);
    panel.setProjectContext(std::filesystem::path(projectDirectory.path().toStdString()), {});
    panel.loadFiles();
    REQUIRE(waitForPopulation(panel, 15000));

    QComboBox* sourceScope = nullptr;
    for (auto* combo : panel.findChildren<QComboBox*>()) {
        if (combo->findData(QStringLiteral("all")) >= 0) {
            sourceScope = combo;
            break;
        }
    }
    REQUIRE(sourceScope != nullptr);
    CHECK(sourceScope->findData(QStringLiteral("external")) == -1);

    QPushButton* importButton = nullptr;
    for (auto* button : panel.findChildren<QPushButton*>()) {
        if (button->text() == QStringLiteral("Import into Project")) {
            importButton = button;
            break;
        }
    }
    REQUIRE(importButton != nullptr);
    CHECK_FALSE(importButton->isEnabled());

    auto* tree = panel.findChild<QTreeView*>();
    REQUIRE(tree != nullptr);
    const QModelIndex resourceIndex = findFileIndex(tree->model(), QStringLiteral("hr_alltlk.frm"));
    REQUIRE(resourceIndex.isValid());
    const QString relativePath = tree->model()->index(resourceIndex.row(), 3, resourceIndex.parent()).data().toString();
    REQUIRE_FALSE(relativePath.isEmpty());

    bool openedReference = false;
    QObject::connect(&panel, &FileBrowserPanel::fileDoubleClicked, &panel,
        [&openedReference](const QString&) { openedReference = true; });
    panel.onTreeItemDoubleClicked(resourceIndex);
    CHECK_FALSE(openedReference);

    QString importedRelativePath;
    QObject::connect(&panel, &FileBrowserPanel::projectResourceImported, &panel,
        [&importedRelativePath](const QString& path) { importedRelativePath = path; });

    tree->setCurrentIndex(resourceIndex);
    CHECK(importButton->isEnabled());
    importButton->click();

    CHECK(importedRelativePath == relativePath);
    const QString importedPath = QDir(projectDirectory.path()).filePath(relativePath);
    CHECK(QFileInfo::exists(importedPath));
    CHECK(QFileInfo(importedPath).size() > 0);

    if (rememberedProjectOnly.isValid()) {
        QSettings().setValue("fileBrowser/projectOnly", rememberedProjectOnly);
    } else {
        QSettings().remove("fileBrowser/projectOnly");
    }
}


TEST_CASE("FileBrowserPanel shows independent reference namespaces when the target VFS is empty", "[qt][filebrowser][external-source]") {
    const QVariant rememberedProjectOnly = QSettings().value("fileBrowser/projectOnly");
    QSettings().setValue("fileBrowser/projectOnly", false);

    QTemporaryDir root;
    REQUIRE(root.isValid());
    const QString sonoraPath = QDir(root.path()).filePath(QStringLiteral("Sonora"));
    const QString restorationPath = QDir(root.path()).filePath(QStringLiteral("Restoration"));
    REQUIRE(QDir().mkpath(QDir(sonoraPath).filePath(QStringLiteral("proto/items"))));
    REQUIRE(QDir().mkpath(QDir(restorationPath).filePath(QStringLiteral("proto/items"))));
    QFile sonoraList(QDir(sonoraPath).filePath(QStringLiteral("proto/items/items.lst")));
    REQUIRE(sonoraList.open(QIODevice::WriteOnly));
    REQUIRE(sonoraList.write("sonora_item.pro\r\n") > 0);
    sonoraList.close();
    QFile restorationList(QDir(restorationPath).filePath(QStringLiteral("proto/items/items.lst")));
    REQUIRE(restorationList.open(QIODevice::WriteOnly));
    REQUIRE(restorationList.write("restoration_item.pro\r\n") > 0);
    restorationList.close();

    auto resources = std::make_shared<resource::GameResources>();
    auto settings = std::make_shared<Settings>();
    resource::ExternalResourceSourceManager externalSources;
    std::string error;
    const auto sonora = externalSources.mount(
        std::filesystem::path(sonoraPath.toStdU16String()), "source-sonora", "Sonora", &error);
    REQUIRE(sonora.has_value());
    CHECK(error.empty());
    const auto restoration = externalSources.mount(
        std::filesystem::path(restorationPath.toStdU16String()), "source-restoration", "Restoration", &error);
    REQUIRE(restoration.has_value());
    CHECK(error.empty());

    FileBrowserPanel panel(resources, settings);
    // Attaching the manager starts the initial population, including its private sources.
    panel.setExternalResourceSourceManager(&externalSources);
    REQUIRE(waitForPopulation(panel, 15000));

    auto* tree = panel.findChild<QTreeView*>();
    REQUIRE(tree != nullptr);
    const QAbstractItemModel* model = tree->model();
    CHECK(modelContains(model, 0, QStringLiteral("Sonora")));
    CHECK(modelContains(model, 0, QStringLiteral("Restoration")));
    CHECK(modelContains(model, 0, QStringLiteral("items.lst")));

    const auto findSourceFile = [model](auto&& self, const QString& fileName, const QString& sourceId,
        const QModelIndex& parent) -> QModelIndex {
        for (int row = 0; row < model->rowCount(parent); ++row) {
            const QModelIndex index = model->index(row, 0, parent);
            if (index.data(Qt::DisplayRole).toString() == fileName
                && index.data(Qt::UserRole + 5).toString() == sourceId) {
                return index;
            }
            const QModelIndex nested = self(self, fileName, sourceId, index);
            if (nested.isValid()) {
                return nested;
            }
        }
        return {};
    };

    const QModelIndex sonoraIndex = findSourceFile(findSourceFile,
        QStringLiteral("items.lst"), QStringLiteral("source-sonora"), QModelIndex());
    const QModelIndex restorationIndex = findSourceFile(findSourceFile,
        QStringLiteral("items.lst"), QStringLiteral("source-restoration"), QModelIndex());
    REQUIRE(sonoraIndex.isValid());
    REQUIRE(restorationIndex.isValid());
    CHECK(sonoraIndex.data(Qt::UserRole + 2).toString() == QStringLiteral("proto/items/items.lst"));
    CHECK(restorationIndex.data(Qt::UserRole + 2).toString() == QStringLiteral("proto/items/items.lst"));
    CHECK(sonoraIndex.data(Qt::UserRole + 5).toString() != restorationIndex.data(Qt::UserRole + 5).toString());

    QPushButton* mountButton = nullptr;
    for (auto* button : panel.findChildren<QPushButton*>()) {
        if (button->text() == QStringLiteral("Mount Resources...")) {
            mountButton = button;
            break;
        }
    }
    REQUIRE(mountButton != nullptr);
    REQUIRE(mountButton->menu() != nullptr);
    CHECK(mountButton->menu()->actions().size() == 2);
    CHECK(mountButton->menu()->actions().at(0)->text() == QStringLiteral("Mount Folder..."));
    CHECK(mountButton->menu()->actions().at(1)->text() == QStringLiteral("Mount .DAT Archive..."));

    if (rememberedProjectOnly.isValid()) {
        QSettings().setValue("fileBrowser/projectOnly", rememberedProjectOnly);
    } else {
        QSettings().remove("fileBrowser/projectOnly");
    }
}

TEST_CASE("FileBrowserPanel displays nested files from extracted master.dat folder layers", "[qt][filebrowser][external-source]") {
    const QVariant rememberedProjectOnly = QSettings().value("fileBrowser/projectOnly");
    QSettings().setValue("fileBrowser/projectOnly", false);

    QTemporaryDir root;
    REQUIRE(root.isValid());
    const QString sonoraPath = QDir(root.path()).filePath(QStringLiteral("Sonora"));
    const auto writeFixture = [](const QString& path, const QByteArray& contents) {
        REQUIRE(QDir().mkpath(QFileInfo(path).absolutePath()));
        QFile file(path);
        REQUIRE(file.open(QIODevice::WriteOnly));
        REQUIRE(file.write(contents) == contents.size());
        file.close();
    };
    writeFixture(QDir(sonoraPath).filePath(QStringLiteral("master.dat/proto/items/items.lst")), {});
    writeFixture(QDir(sonoraPath).filePath(QStringLiteral("critter.dat/art/critters/00000001.frm")), "frm");
    writeFixture(QDir(sonoraPath).filePath(QStringLiteral("data/maps/worldmap.txt")), "map list");

    auto resources = std::make_shared<resource::GameResources>();
    auto settings = std::make_shared<Settings>();
    resource::ExternalResourceSourceManager externalSources;
    std::string error;
    const auto sonora = externalSources.mount(
        std::filesystem::path(QDir(sonoraPath).filePath(QStringLiteral("master.dat")).toStdU16String()),
        "source-sonora-folder", "Sonora", &error);
    REQUIRE(sonora.has_value());
    CHECK(error.empty());
    REQUIRE(sonora->layers.size() == 3);

    FileBrowserPanel panel(resources, settings);
    panel.setExternalResourceSourceManager(&externalSources);
    REQUIRE(waitForPopulation(panel, 15000));

    auto* tree = panel.findChild<QTreeView*>();
    REQUIRE(tree != nullptr);
    const QAbstractItemModel* model = tree->model();
    const QModelIndex itemsList = findFileIndex(model, QStringLiteral("items.lst"));
    const QModelIndex critterFrm = findFileIndex(model, QStringLiteral("00000001.frm"));
    const QModelIndex worldmapList = findFileIndex(model, QStringLiteral("worldmap.txt"));
    REQUIRE(itemsList.isValid());
    REQUIRE(critterFrm.isValid());
    REQUIRE(worldmapList.isValid());
    CHECK(model->index(itemsList.row(), 3, itemsList.parent()).data().toString()
        == QStringLiteral("proto/items/items.lst"));
    CHECK(model->index(critterFrm.row(), 3, critterFrm.parent()).data().toString()
        == QStringLiteral("art/critters/00000001.frm"));
    CHECK(model->index(worldmapList.row(), 3, worldmapList.parent()).data().toString()
        == QStringLiteral("maps/worldmap.txt"));

    if (rememberedProjectOnly.isValid()) {
        QSettings().setValue("fileBrowser/projectOnly", rememberedProjectOnly);
    } else {
        QSettings().remove("fileBrowser/projectOnly");
    }
}

TEST_CASE("FileBrowserPanel refresh rescans mounted project folders", "[qt][filebrowser]") {
    const QVariant rememberedProjectOnly = QSettings().value("fileBrowser/projectOnly");
    QSettings().setValue("fileBrowser/projectOnly", false);

    QTemporaryDir projectDirectory;
    REQUIRE(projectDirectory.isValid());
    REQUIRE(QDir(projectDirectory.path()).mkpath(QStringLiteral("MAPS")));

    // Start with one mounted file so the initial browser population has a valid
    // non-empty resource list. The test then adds a second file after mounting.
    QFile existingMap(QDir(projectDirectory.path()).filePath(QStringLiteral("MAPS/existing-map.map")));
    REQUIRE(existingMap.open(QIODevice::WriteOnly));
    REQUIRE(existingMap.write("existing map fixture") > 0);
    existingMap.close();

    auto resources = std::make_shared<resource::GameResources>();
    resources->files().addDataPath(projectDirectory.path().toStdString());
    auto settings = std::make_shared<Settings>();

    FileBrowserPanel panel(resources, settings);
    panel.setProjectContext(std::filesystem::path(projectDirectory.path().toStdString()), {});
    panel.loadFiles();
    REQUIRE(waitForPopulation(panel, 15000));

    auto* tree = panel.findChild<QTreeView*>();
    REQUIRE(tree != nullptr);
    CHECK(modelContains(tree->model(), 0, QStringLiteral("existing-map.map")));
    CHECK_FALSE(modelContains(tree->model(), 0, QStringLiteral("fresh-map.map")));

    QFile newMap(QDir(projectDirectory.path()).filePath(QStringLiteral("MAPS/fresh-map.map")));
    REQUIRE(newMap.open(QIODevice::WriteOnly));
    REQUIRE(newMap.write("map fixture") > 0);
    newMap.close();

    // The mounted NativeFileSystem has not rescanned yet, so the new file remains
    // invisible until the same refresh operation used by the VFB Refresh button.
    CHECK_FALSE(modelContains(tree->model(), 0, QStringLiteral("fresh-map.map")));

    QPushButton* refreshButton = nullptr;
    for (auto* button : panel.findChildren<QPushButton*>()) {
        if (button->text() == QStringLiteral("Refresh")) {
            refreshButton = button;
            break;
        }
    }
    REQUIRE(refreshButton != nullptr);
    refreshButton->click();
    REQUIRE(waitForPopulation(panel, 15000));
    CHECK(modelContains(tree->model(), 0, QStringLiteral("fresh-map.map")));

    if (rememberedProjectOnly.isValid()) {
        QSettings().setValue("fileBrowser/projectOnly", rememberedProjectOnly);
    } else {
        QSettings().remove("fileBrowser/projectOnly");
    }
}

