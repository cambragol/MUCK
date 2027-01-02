#include <catch2/catch_test_macros.hpp>

#include "project/Project.h"
#include "resource/GameResources.h"
#include "resource/ExternalResourceSourceManager.h"
#include "ui/Settings.h"
#include "ui/dialogs/FissionGameContentProjectDialog.h"

#include <QApplication>
#include <QDialog>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QTabWidget>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QTimer>
#include <QTreeView>
#include <QAbstractItemModel>
#include <QModelIndex>
#include <QItemSelectionModel>
#include <QSettings>

#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <string>

using namespace geck;

namespace {

QModelIndex findDisplayedFile(const QAbstractItemModel* model, const QString& text,
    const QModelIndex& parent = QModelIndex())
{
    if (model == nullptr) {
        return {};
    }
    for (int row = 0; row < model->rowCount(parent); ++row) {
        const QModelIndex index = model->index(row, 0, parent);
        if (index.data(Qt::DisplayRole).toString() == text) {
            return index;
        }
        const QModelIndex nested = findDisplayedFile(model, text, index);
        if (nested.isValid()) {
            return nested;
        }
    }
    return {};
}

project::ProjectDescriptor makeDescriptor()
{
    project::ProjectDescriptor descriptor;
    descriptor.projectId = "123e4567-e89b-42d3-a456-426614174000";
    descriptor.displayName = "Game Content UI Test";
    descriptor.internalName = "game_content_ui_test";
    descriptor.target = project::TargetProfileId::FissionFallout2;
    return descriptor;
}

} // namespace

TEST_CASE("FISSION game content dialog retains symbolic Quest references and locks stable offsets",
    "[qt][project][fission][game-content]")
{
    QTemporaryDir temporary;
    REQUIRE(temporary.isValid());

    const std::filesystem::path workspaceRoot =
        std::filesystem::path(temporary.path().toStdString()) / "GameContentProject";
    project::Project projectModel = project::Project::create(makeDescriptor(), workspaceRoot);
    std::string error;
    REQUIRE(projectModel.createWorkspace(&error));

    project::FissionGameContentProject content;
    content.gvars.push_back({ "QUEST_STAGE", 0, "UI test variable" });
    content.gvars.push_back({ "QUEST_TERMINAL", 0, "Second UI test variable" });
    project::FissionQuestDefinition quest;
    quest.offset = 23;
    quest.areaName = "MissingArea";
    quest.gvar.modName = projectModel.descriptor().internalName;
    quest.gvar.symbol = "QUEST_STAGE";
    quest.displayThreshold = 1;
    quest.completedThreshold = 4;
    quest.description = "The quest description remains attached to its symbolic GVAR.";
    content.quests.push_back(quest);

    project::FissionHolodiskDefinition holodisk;
    holodisk.blockKey = "vault_log";
    holodisk.gvar.modName = projectModel.descriptor().internalName;
    holodisk.gvar.symbol = "QUEST_STAGE";
    holodisk.title = "Vault Log";
    holodisk.audio = "VAULT_LOG";
    holodisk.body = "First line\n\nSecond paragraph";
    content.holodisks.push_back(holodisk);

    resource::GameResources resources;
    FissionGameContentProjectDialog dialog(
        projectModel, content, resources, FissionGameContentProjectDialog::Page::Quests);

    auto* tabs = dialog.findChild<QTabWidget*>(QStringLiteral("fissionGameContentTabs"));
    auto* gvarTable = dialog.findChild<QTableWidget*>(QStringLiteral("fissionGvarTable"));
    auto* questTable = dialog.findChild<QTableWidget*>(QStringLiteral("fissionQuestTable"));
    auto* holodiskTable = dialog.findChild<QTableWidget*>(QStringLiteral("fissionHolodiskTable"));
    auto* editQuest = dialog.findChild<QPushButton*>(QStringLiteral("editFissionQuestButton"));
    auto* addHolodisk = dialog.findChild<QPushButton*>(QStringLiteral("addFissionHolodiskButton"));
    auto* editHolodisk = dialog.findChild<QPushButton*>(QStringLiteral("editFissionHolodiskButton"));
    auto* findReferences = dialog.findChild<QPushButton*>(QStringLiteral("findFissionGvarReferencesButton"));
    REQUIRE(tabs != nullptr);
    REQUIRE(gvarTable != nullptr);
    REQUIRE(questTable != nullptr);
    REQUIRE(holodiskTable != nullptr);
    REQUIRE(editQuest != nullptr);
    REQUIRE(addHolodisk != nullptr);
    REQUIRE(editHolodisk != nullptr);
    REQUIRE(findReferences != nullptr);

    CHECK(tabs->count() == 4);
    CHECK(tabs->tabText(3) == QStringLiteral("NPC Presentation"));
    CHECK(tabs->currentIndex() == 1);
    REQUIRE(gvarTable->rowCount() == 2);
    CHECK(gvarTable->item(0, 0)->text() == QStringLiteral("QUEST_STAGE"));
    CHECK_FALSE(findReferences->isEnabled());
    gvarTable->selectRow(0);
    QCoreApplication::processEvents();
    CHECK(findReferences->isEnabled());
    REQUIRE(questTable->rowCount() == 1);
    CHECK(questTable->item(0, 0)->text() == QStringLiteral("23"));
    CHECK(questTable->item(0, 2)->text() == QStringLiteral("MissingArea"));
    CHECK(questTable->item(0, 3)->text().contains(QStringLiteral("QUEST_STAGE")));

    REQUIRE(holodiskTable->rowCount() == 1);
    CHECK(holodiskTable->item(0, 0)->text() == QStringLiteral("vault_log"));
    CHECK(holodiskTable->item(0, 1)->text().contains(QStringLiteral("QUEST_STAGE")));
    CHECK(holodiskTable->item(0, 3)->text() == QStringLiteral("Vault Log"));

    holodiskTable->selectRow(0);
    QCoreApplication::processEvents();
    REQUIRE(editHolodisk->isEnabled());

    bool observedHolodiskEditDialog = false;
    bool blockKeyWasLocked = false;
    bool holodiskGvarWasRetained = false;
    bool holodiskBodyWasRetained = false;
    QTimer::singleShot(0, [&] {
        QWidget* modal = QApplication::activeModalWidget();
        if (modal == nullptr) {
            return;
        }
        auto* blockKey = modal->findChild<QLineEdit*>(QStringLiteral("fissionHolodiskBlockKey"));
        auto* gvar = modal->findChild<QComboBox*>(QStringLiteral("fissionHolodiskGvar"));
        auto* body = modal->findChild<QPlainTextEdit*>(QStringLiteral("fissionHolodiskBody"));
        auto* buttons = modal->findChild<QDialogButtonBox*>();
        if (blockKey == nullptr || gvar == nullptr || body == nullptr || buttons == nullptr) {
            return;
        }
        observedHolodiskEditDialog = true;
        blockKeyWasLocked = !blockKey->isEnabled() && blockKey->text() == QStringLiteral("vault_log");
        holodiskGvarWasRetained = gvar->currentText().contains(QStringLiteral("QUEST_STAGE"));
        holodiskBodyWasRetained = body->toPlainText() == QStringLiteral("First line\n\nSecond paragraph");
        buttons->button(QDialogButtonBox::Cancel)->click();
    });
    editHolodisk->click();

    CHECK(observedHolodiskEditDialog);
    CHECK(blockKeyWasLocked);
    CHECK(holodiskGvarWasRetained);
    CHECK(holodiskBodyWasRetained);

    bool observedNewHolodiskDialog = false;
    bool newBlockKeyWasEditable = false;
    QTimer::singleShot(0, [&] {
        QWidget* modal = QApplication::activeModalWidget();
        if (modal == nullptr) {
            return;
        }
        auto* blockKey = modal->findChild<QLineEdit*>(QStringLiteral("fissionHolodiskBlockKey"));
        auto* gvar = modal->findChild<QComboBox*>(QStringLiteral("fissionHolodiskGvar"));
        auto* title = modal->findChild<QLineEdit*>(QStringLiteral("fissionHolodiskTitle"));
        auto* body = modal->findChild<QPlainTextEdit*>(QStringLiteral("fissionHolodiskBody"));
        auto* buttons = modal->findChild<QDialogButtonBox*>();
        if (blockKey == nullptr || gvar == nullptr || title == nullptr || body == nullptr || buttons == nullptr) {
            return;
        }
        observedNewHolodiskDialog = true;
        newBlockKeyWasEditable = blockKey->isEnabled();
        blockKey->setText(QStringLiteral("terminal_log"));
        for (int index = 0; index < gvar->count(); ++index) {
            if (gvar->itemText(index).contains(QStringLiteral("QUEST_TERMINAL"))) {
                gvar->setCurrentIndex(index);
                break;
            }
        }
        title->setText(QStringLiteral("Terminal Log"));
        body->setPlainText(QStringLiteral("A newly authored holodisk."));
        buttons->button(QDialogButtonBox::Save)->click();
    });
    addHolodisk->click();

    CHECK(observedNewHolodiskDialog);
    CHECK(newBlockKeyWasEditable);
    REQUIRE(holodiskTable->rowCount() == 2);
    CHECK(holodiskTable->item(1, 0)->text() == QStringLiteral("terminal_log"));
    CHECK(holodiskTable->item(1, 1)->text().contains(QStringLiteral("QUEST_TERMINAL")));

    questTable->selectRow(0);
    QCoreApplication::processEvents();
    REQUIRE(editQuest->isEnabled());

    bool observedEditDialog = false;
    bool offsetWasLocked = false;
    bool areaReferenceWasRetained = false;
    bool gvarReferenceWasRetained = false;
    QTimer::singleShot(0, [&] {
        QWidget* modal = QApplication::activeModalWidget();
        if (modal == nullptr) {
            return;
        }
        auto* offset = modal->findChild<QSpinBox*>(QStringLiteral("fissionQuestOffset"));
        auto* area = modal->findChild<QComboBox*>(QStringLiteral("fissionQuestArea"));
        auto* gvar = modal->findChild<QComboBox*>(QStringLiteral("fissionQuestGvar"));
        auto* buttons = modal->findChild<QDialogButtonBox*>();
        if (offset == nullptr || area == nullptr || gvar == nullptr || buttons == nullptr) {
            return;
        }
        observedEditDialog = true;
        offsetWasLocked = !offset->isEnabled() && offset->value() == 23;
        areaReferenceWasRetained = area->currentData().toString() == QStringLiteral("MissingArea");
        gvarReferenceWasRetained = gvar->currentText().contains(QStringLiteral("QUEST_STAGE"));
        buttons->button(QDialogButtonBox::Cancel)->click();
    });
    editQuest->click();

    CHECK(observedEditDialog);
    CHECK(offsetWasLocked);
    CHECK(areaReferenceWasRetained);
    CHECK(gvarReferenceWasRetained);
}

TEST_CASE("FISSION NPC presentation manager registers talking heads in the shared project model",
    "[qt][project][fission][game-content][npc-presentation]")
{
    QTemporaryDir temporary;
    REQUIRE(temporary.isValid());
    const std::filesystem::path workspaceRoot =
        std::filesystem::path(temporary.path().toStdString()) / "NpcPresentationProject";
    project::Project projectModel = project::Project::create(makeDescriptor(), workspaceRoot);
    std::string error;
    REQUIRE(projectModel.createWorkspace(&error));

    project::FissionGameContentProject content;
    const std::filesystem::path gameData =
        std::filesystem::path(temporary.path().toStdString()) / "MountedGameData";
    std::filesystem::create_directories(gameData / "art" / "backgrnd");
    std::filesystem::create_directories(gameData / "art" / "heads");
    std::filesystem::create_directories(workspaceRoot / "art" / "heads");
    {
        std::ofstream list(gameData / "art" / "backgrnd" / "backgrnd.lst");
        REQUIRE(list.is_open());
        list << "vault_default.frm\n";
    }
    {
        std::ofstream frm(gameData / "art" / "backgrnd" / "vault_default.frm", std::ios::binary);
        REQUIRE(frm.is_open());
        frm << "test background FRM";
    }
    {
        std::ofstream frm(gameData / "art" / "heads" / "vault_head.frm", std::ios::binary);
        REQUIRE(frm.is_open());
        frm << "test head FRM";
    }
    {
        std::ofstream frm(workspaceRoot / "art" / "heads" / "project_head.frm", std::ios::binary);
        REQUIRE(frm.is_open());
        frm << "project head FRM";
    }
    const std::filesystem::path externalRoot =
        std::filesystem::path(temporary.path().toStdString()) / "OtherGameReference";
    std::filesystem::create_directories(externalRoot / "art" / "heads");
    {
        std::ofstream frm(externalRoot / "art" / "heads" / "foreign_head.frm", std::ios::binary);
        REQUIRE(frm.is_open());
        frm << "foreign reference head FRM";
    }
    auto resources = std::make_shared<resource::GameResources>();
    resources->files().addDataPath(gameData);
    resources->files().addDataPath(workspaceRoot);
    auto settings = std::make_shared<Settings>();
    resource::ExternalResourceSourceManager externalSources;
    const auto externalMount = externalSources.mount(externalRoot, "other-game", "Other Game Reference", &error);
    REQUIRE(externalMount.has_value());
    FissionGameContentProjectDialog dialog(
        projectModel, content, *resources, FissionGameContentProjectDialog::Page::NpcPresentation);
    dialog.setResourceBrowserContext(settings, resources, &externalSources, { gameData });

    auto* tabs = dialog.findChild<QTabWidget*>(QStringLiteral("fissionGameContentTabs"));
    auto* headTable = dialog.findChild<QTableWidget*>(QStringLiteral("fissionHeadTable"));
    auto* backgroundTable = dialog.findChild<QTableWidget*>(QStringLiteral("fissionBackgroundTable"));
    auto* addHead = dialog.findChild<QPushButton*>(QStringLiteral("addFissionHeadButton"));
    REQUIRE(tabs != nullptr);
    REQUIRE(headTable != nullptr);
    REQUIRE(backgroundTable != nullptr);
    REQUIRE(addHead != nullptr);
    CHECK(tabs->count() == 4);
    CHECK(tabs->currentIndex() == 3);
    CHECK(headTable->rowCount() == 0);
    CHECK(backgroundTable->rowCount() == 0);

    bool observedPicker = false;
    bool selectedHeadWasReadOnly = false;
    bool vanillaBackgroundWasAvailable = false;
    bool projectAndTargetScopeSelected = false;
    bool projectAndTargetResourcesVisible = false;
    bool externalReferenceExcluded = false;
    bool savedProjectOnlyPreferencePreservedInPicker = false;
    int headPickerAttempts = 0;
    QTimer headAutomation;
    headAutomation.setInterval(20);
    QObject::connect(&headAutomation, &QTimer::timeout, &dialog, [&] {
        QWidget* modal = QApplication::activeModalWidget();
        if (modal == nullptr) {
            if (headPickerAttempts++ > 200) headAutomation.stop();
            return;
        }
        if (modal->objectName() == QStringLiteral("mountedFrmPickerDialog")) {
            observedPicker = true;
            auto* tree = modal->findChild<QTreeView*>(QStringLiteral("fileBrowserResourcePickerTree"));
            auto* model = tree ? tree->model() : nullptr;
            auto* scope = modal->findChild<QComboBox*>(QStringLiteral("fileBrowserSourceScope"));
            projectAndTargetScopeSelected = scope != nullptr
                && scope->currentData().toString() == QStringLiteral("project-target");
            savedProjectOnlyPreferencePreservedInPicker =
                QSettings().value(QStringLiteral("fileBrowser/projectOnly"), false).toBool();
            const auto matches = findDisplayedFile(model, QStringLiteral("vault_head.frm"));
            const auto projectMatches = findDisplayedFile(model, QStringLiteral("project_head.frm"));
            const auto externalMatches = findDisplayedFile(model, QStringLiteral("foreign_head.frm"));
            projectAndTargetResourcesVisible = matches.isValid() && projectMatches.isValid();
            externalReferenceExcluded = !externalMatches.isValid();
            if (matches.isValid()) {
                tree->setCurrentIndex(matches);
                auto* select = modal->findChild<QPushButton*>(QStringLiteral("selectMountedFrmButton"));
                if (select && select->isEnabled()) {
                    QObject::connect(select, &QPushButton::clicked, &dialog, [&] {
                        QTimer::singleShot(0, &dialog, [&] {
                            QWidget* editor = QApplication::activeModalWidget();
                            if (editor == nullptr || editor->objectName() != QStringLiteral("editFissionHeadDialog")) return;
                            auto* name = editor->findChild<QLineEdit*>(QStringLiteral("fissionHeadAssetName"));
                            auto* good = editor->findChild<QSpinBox*>(QStringLiteral("fissionHeadGoodFidgets"));
                            auto* neutral = editor->findChild<QSpinBox*>(QStringLiteral("fissionHeadNeutralFidgets"));
                            auto* bad = editor->findChild<QSpinBox*>(QStringLiteral("fissionHeadBadFidgets"));
                            auto* background = editor->findChild<QComboBox*>(QStringLiteral("fissionHeadStaticBackground"));
                            auto* buttons = editor->findChild<QDialogButtonBox*>();
                            if (!name || !good || !neutral || !bad || !background || !buttons) return;
                            selectedHeadWasReadOnly = name->isReadOnly()
                                && name->text() == QStringLiteral("vault_head");
                            vanillaBackgroundWasAvailable = background->findData(QStringLiteral("vault_default")) >= 0;
                            good->setValue(3);
                            neutral->setValue(2);
                            bad->setValue(1);
                            headAutomation.stop();
                            buttons->button(QDialogButtonBox::Save)->click();
                        });
                    }, Qt::DirectConnection);
                    select->click();
                    return;
                }
            }
            if (++headPickerAttempts > 200) {
                if (auto* buttons = modal->findChild<QDialogButtonBox*>()) {
                    buttons->button(QDialogButtonBox::Cancel)->click();
                }
                headAutomation.stop();
            }
            return;
        }
        if (++headPickerAttempts > 200) {
            if (auto* unexpected = qobject_cast<QDialog*>(modal)) unexpected->reject();
            headAutomation.stop();
        }
    });
    QSettings fileBrowserSettings;
    const QVariant previousProjectOnly = fileBrowserSettings.value(QStringLiteral("fileBrowser/projectOnly"));
    const bool hadPreviousProjectOnly = fileBrowserSettings.contains(QStringLiteral("fileBrowser/projectOnly"));
    fileBrowserSettings.setValue(QStringLiteral("fileBrowser/projectOnly"), true);
    headAutomation.start();
    addHead->click();
    headAutomation.stop();
    if (hadPreviousProjectOnly) {
        fileBrowserSettings.setValue(QStringLiteral("fileBrowser/projectOnly"), previousProjectOnly);
    } else {
        fileBrowserSettings.remove(QStringLiteral("fileBrowser/projectOnly"));
    }

    CHECK(fileBrowserSettings.value(QStringLiteral("fileBrowser/projectOnly")).toBool() == (hadPreviousProjectOnly ? previousProjectOnly.toBool() : false));
    CHECK(observedPicker);
    CHECK(projectAndTargetScopeSelected);
    CHECK(savedProjectOnlyPreferencePreservedInPicker);
    CHECK(projectAndTargetResourcesVisible);
    CHECK(externalReferenceExcluded);
    CHECK(selectedHeadWasReadOnly);
    CHECK(vanillaBackgroundWasAvailable);
    REQUIRE(headTable->rowCount() == 1);
    CHECK(headTable->item(0, 0)->text() == QStringLiteral("vault_head"));
    CHECK(headTable->item(0, 2)->text() == QStringLiteral("3"));
    CHECK(headTable->item(0, 3)->text() == QStringLiteral("2"));
    CHECK(headTable->item(0, 4)->text() == QStringLiteral("1"));

    auto* addBackground = dialog.findChild<QPushButton*>(QStringLiteral("addFissionBackgroundButton"));
    REQUIRE(addBackground != nullptr);
    bool backgroundPickerObserved = false;
    int backgroundAttempts = 0;
    QTimer backgroundAutomation;
    backgroundAutomation.setInterval(20);
    QObject::connect(&backgroundAutomation, &QTimer::timeout, &dialog, [&] {
        QWidget* modal = QApplication::activeModalWidget();
        if (modal && modal->objectName() == QStringLiteral("mountedFrmPickerDialog")) {
            backgroundPickerObserved = true;
            auto* tree = modal->findChild<QTreeView*>(QStringLiteral("fileBrowserResourcePickerTree"));
            auto* model = tree ? tree->model() : nullptr;
            const auto matches = findDisplayedFile(model, QStringLiteral("vault_default.frm"));
            if (matches.isValid()) {
                tree->setCurrentIndex(matches);
                auto* select = modal->findChild<QPushButton*>(QStringLiteral("selectMountedFrmButton"));
                if (select && select->isEnabled()) {
                    select->click();
                    return;
                }
            }
            if (++backgroundAttempts > 200) {
                if (auto* buttons = modal->findChild<QDialogButtonBox*>()) {
                    buttons->button(QDialogButtonBox::Cancel)->click();
                }
                backgroundAutomation.stop();
            }
        } else if (backgroundTable->rowCount() == 1) {
            backgroundAutomation.stop();
        } else if (++backgroundAttempts > 200) {
            if (auto* unexpected = qobject_cast<QDialog*>(modal)) unexpected->reject();
            backgroundAutomation.stop();
        }
    });
    backgroundAutomation.start();
    addBackground->click();
    backgroundAutomation.stop();
    CHECK(backgroundPickerObserved);
    REQUIRE(backgroundTable->rowCount() == 1);
    CHECK(backgroundTable->item(0, 0)->text() == QStringLiteral("vault_default"));
}

TEST_CASE("FISSION NPC presentation imports mounted head art through the Virtual File Browser",
    "[qt][project][fission][game-content][npc-presentation][vfb]")
{
    QTemporaryDir temporary;
    REQUIRE(temporary.isValid());
    const std::filesystem::path workspaceRoot =
        std::filesystem::path(temporary.path().toStdString()) / "NpcMountedImportProject";
    project::Project projectModel = project::Project::create(makeDescriptor(), workspaceRoot);
    std::string error;
    REQUIRE(projectModel.createWorkspace(&error));

    const std::filesystem::path targetRoot =
        std::filesystem::path(temporary.path().toStdString()) / "TargetData";
    std::filesystem::create_directories(targetRoot);
    const std::filesystem::path externalRoot =
        std::filesystem::path(temporary.path().toStdString()) / "SonoraReference";
    std::filesystem::create_directories(externalRoot / "art" / "heads");
    std::filesystem::create_directories(externalRoot / "art" / "backgrnd");
    const std::filesystem::path sourceFrm = externalRoot / "art" / "heads" / "foreign_head.frm";
    const std::filesystem::path sourceBackground = externalRoot / "art" / "backgrnd" / "foreign_background.frm";
    {
        std::ofstream frm(sourceFrm, std::ios::binary);
        REQUIRE(frm.is_open());
        frm << "foreign head FRM bytes";
    }
    {
        std::ofstream frm(sourceBackground, std::ios::binary);
        REQUIRE(frm.is_open());
        frm << "foreign background FRM bytes";
    }

    auto resources = std::make_shared<resource::GameResources>();
    resources->files().addDataPath(targetRoot);
    resources->files().addDataPath(workspaceRoot);
    auto settings = std::make_shared<Settings>();
    resource::ExternalResourceSourceManager externalSources;
    const auto mounted = externalSources.mount(externalRoot, "sonora-test", "Sonora Reference", &error);
    REQUIRE(mounted.has_value());

    project::FissionGameContentProject content;
    FissionGameContentProjectDialog dialog(
        projectModel, content, *resources, FissionGameContentProjectDialog::Page::NpcPresentation);
    dialog.setResourceBrowserContext(settings, resources, &externalSources, { targetRoot });
    auto* importHead = dialog.findChild<QPushButton*>(QStringLiteral("importFissionHeadFrmButton"));
    auto* headTable = dialog.findChild<QTableWidget*>(QStringLiteral("fissionHeadTable"));
    auto* importBackground = dialog.findChild<QPushButton*>(QStringLiteral("importFissionBackgroundFrmButton"));
    auto* backgroundTable = dialog.findChild<QTableWidget*>(QStringLiteral("fissionBackgroundTable"));
    REQUIRE(importHead != nullptr);
    REQUIRE(headTable != nullptr);
    REQUIRE(importBackground != nullptr);
    REQUIRE(backgroundTable != nullptr);

    bool importPickerObserved = false;
    bool importButtonWasAvailable = false;
    bool headImportScopeSelected = false;
    int attempts = 0;
    QTimer automation;
    automation.setInterval(20);
    QObject::connect(&automation, &QTimer::timeout, &dialog, [&] {
        QWidget* modal = QApplication::activeModalWidget();
        if (modal && modal->objectName() == QStringLiteral("mountedFrmPickerDialog")) {
            importPickerObserved = true;
            auto* tree = modal->findChild<QTreeView*>(QStringLiteral("fileBrowserResourcePickerTree"));
            auto* model = tree ? tree->model() : nullptr;
            auto* scope = modal->findChild<QComboBox*>(QStringLiteral("fileBrowserSourceScope"));
            headImportScopeSelected = scope != nullptr
                && scope->currentData().toString() == QStringLiteral("all");
            const auto matches = findDisplayedFile(model, QStringLiteral("foreign_head.frm"));
            if (matches.isValid()) {
                tree->setCurrentIndex(matches);
                auto* import = modal->findChild<QPushButton*>(QStringLiteral("fileBrowserImportResourceButton"));
                if (import && import->isEnabled()) {
                    importButtonWasAvailable = true;
                    import->click();
                    return;
                }
            }
            if (++attempts > 200) {
                if (auto* buttons = modal->findChild<QDialogButtonBox*>()) {
                    buttons->button(QDialogButtonBox::Cancel)->click();
                }
                automation.stop();
            }
        } else if (headTable->rowCount() == 1) {
            automation.stop();
        } else if (++attempts > 200) {
            if (auto* unexpected = qobject_cast<QDialog*>(modal)) unexpected->reject();
            automation.stop();
        }
    });
    automation.start();
    importHead->click();
    automation.stop();

    const auto importedFrm = projectModel.workspace().resolveContentPath("art/heads/foreign_head.frm");
    REQUIRE(importedFrm.has_value());
    CHECK(std::filesystem::is_regular_file(*importedFrm));
    CHECK(std::filesystem::is_regular_file(sourceFrm));
    CHECK(importPickerObserved);
    CHECK(importButtonWasAvailable);
    CHECK(headImportScopeSelected);
    REQUIRE(headTable->rowCount() == 1);
    CHECK(headTable->item(0, 0)->text() == QStringLiteral("foreign_head"));

    bool backgroundPickerObserved = false;
    bool backgroundImportButtonWasAvailable = false;
    int backgroundAttempts = 0;
    QTimer backgroundAutomation;
    backgroundAutomation.setInterval(20);
    QObject::connect(&backgroundAutomation, &QTimer::timeout, &dialog, [&] {
        QWidget* modal = QApplication::activeModalWidget();
        if (modal && modal->objectName() == QStringLiteral("mountedFrmPickerDialog")) {
            backgroundPickerObserved = true;
            auto* tree = modal->findChild<QTreeView*>(QStringLiteral("fileBrowserResourcePickerTree"));
            auto* model = tree ? tree->model() : nullptr;
            auto* scope = modal->findChild<QComboBox*>(QStringLiteral("fileBrowserSourceScope"));
            if (scope && scope->currentData().toString() != QStringLiteral("all")) {
                backgroundAutomation.stop();
                if (auto* buttons = modal->findChild<QDialogButtonBox*>()) {
                    buttons->button(QDialogButtonBox::Cancel)->click();
                }
                return;
            }
            const auto matches = findDisplayedFile(model, QStringLiteral("foreign_background.frm"));
            if (matches.isValid()) {
                tree->setCurrentIndex(matches);
                auto* import = modal->findChild<QPushButton*>(QStringLiteral("fileBrowserImportResourceButton"));
                if (import && import->isEnabled()) {
                    backgroundImportButtonWasAvailable = true;
                    import->click();
                    return;
                }
            }
            if (++backgroundAttempts > 200) {
                if (auto* buttons = modal->findChild<QDialogButtonBox*>()) {
                    buttons->button(QDialogButtonBox::Cancel)->click();
                }
                backgroundAutomation.stop();
            }
        } else if (backgroundTable->rowCount() == 1) {
            backgroundAutomation.stop();
        } else if (++backgroundAttempts > 200) {
            if (auto* unexpected = qobject_cast<QDialog*>(modal)) unexpected->reject();
            backgroundAutomation.stop();
        }
    });
    backgroundAutomation.start();
    importBackground->click();
    backgroundAutomation.stop();

    const auto importedBackground = projectModel.workspace().resolveContentPath("art/backgrnd/foreign_background.frm");
    REQUIRE(importedBackground.has_value());
    CHECK(std::filesystem::is_regular_file(*importedBackground));
    CHECK(std::filesystem::is_regular_file(sourceBackground));
    CHECK(backgroundPickerObserved);
    CHECK(backgroundImportButtonWasAvailable);
    REQUIRE(backgroundTable->rowCount() == 1);
    CHECK(backgroundTable->item(0, 0)->text() == QStringLiteral("foreign_background"));
}
