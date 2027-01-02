#include <catch2/catch_test_macros.hpp>

#include "project/Project.h"
#include "resource/GameResources.h"
#include "resource/ExternalResourceSourceManager.h"
#include "ui/dialogs/FissionGameContentProjectDialog.h"

#include <QApplication>
#include <QDialog>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QTabWidget>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QTimer>
#include <QSettings>

#include <array>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

using namespace geck;

namespace {

void writeTextFile(const std::filesystem::path& path, std::string_view contents)
{
    std::filesystem::create_directories(path.parent_path());
    std::ofstream output(path, std::ios::binary);
    REQUIRE(output.is_open());
    output << contents;
}

void writeHeadArtSet(const std::filesystem::path& headDirectory, std::string_view baseName,
    const std::vector<std::string_view>& numberedFidgets = {})
{
    static constexpr std::array<std::string_view, 12> required = {
        "gv", "gf0", "gn", "ng", "nf0", "nb", "bn", "bf0", "bv", "gp", "np", "bp"
    };
    std::filesystem::create_directories(headDirectory);
    for (const auto suffix : required) {
        writeTextFile(headDirectory / (std::string(baseName) + std::string(suffix) + ".frm"), "test FRM");
    }
    for (const auto suffix : numberedFidgets) {
        writeTextFile(headDirectory / (std::string(baseName) + std::string(suffix) + ".frm"), "test fidget FRM");
    }
}

int tableRowForName(const QTableWidget* table, const QString& name)
{
    if (table == nullptr) return -1;
    for (int row = 0; row < table->rowCount(); ++row) {
        const auto* item = table->item(row, 0);
        if (item != nullptr && item->text() == name) return row;
    }
    return -1;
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

TEST_CASE("FISSION NPC presentation registers complete talking-head base-name sets",
    "[qt][project][fission][game-content][npc-presentation]")
{
    QTemporaryDir temporary;
    REQUIRE(temporary.isValid());
    const std::filesystem::path tempRoot(temporary.path().toStdString());
    const std::filesystem::path workspaceRoot = tempRoot / "NpcPresentationProject";
    project::Project projectModel = project::Project::create(makeDescriptor(), workspaceRoot);
    std::string error;
    REQUIRE(projectModel.createWorkspace(&error));

    const std::filesystem::path gameData = tempRoot / "MountedGameData";
    writeTextFile(gameData / "art/heads/heads.lst", "vault_head\nincomplete_head\nsonora_head\n");
    writeHeadArtSet(gameData / "art/heads", "incomplete_head");
    std::filesystem::remove(gameData / "art/heads/incomplete_headgn.frm");
    writeHeadArtSet(gameData / "art/heads", "sonora_head", { "gf1", "gf2", "nf1", "bf1" });
    for (const auto suffix : { "gp", "np", "bp" }) {
        std::filesystem::remove(gameData / "art/heads" / (std::string("sonora_head") + suffix + ".frm"));
    }
    writeHeadArtSet(gameData / "art/heads", "vault_head",
        { "gf1", "gf2", "gf3", "nf1", "nf2", "bf1", "bf7" });
    writeTextFile(gameData / "art/backgrnd/backgrnd.lst", "vault_default.frm\n");
    writeTextFile(gameData / "art/backgrnd/vault_default.frm", "background FRM");

    // The project owns a second listed head. It is visible in this project's
    // resource stack, but is not copied or adopted by registration.
    writeHeadArtSet(workspaceRoot / "art/heads", "project_head");
    writeTextFile(workspaceRoot / "art/heads/heads_game_content_ui_test.lst", "project_head,0,0,0\n");

    const std::filesystem::path externalRoot = tempRoot / "OtherGameReference";
    writeTextFile(externalRoot / "art/heads/heads.lst", "foreign_head\n");
    writeHeadArtSet(externalRoot / "art/heads", "foreign_head", { "gf1", "nf1", "bf1" });

    auto resources = std::make_shared<resource::GameResources>();
    resources->files().addDataPath(gameData);
    resources->files().addDataPath(workspaceRoot);
    resource::ExternalResourceSourceManager externalSources;
    const auto externalMount = externalSources.mount(externalRoot, "other-game", "Other Game Reference", &error);
    REQUIRE(externalMount.has_value());

    project::FissionGameContentProject content;
    FissionGameContentProjectDialog dialog(
        projectModel, content, *resources, FissionGameContentProjectDialog::Page::NpcPresentation);
    dialog.setMountedResourceContext(resources, &externalSources);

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
    CHECK(headTable->horizontalHeader()->sectionResizeMode(0) == QHeaderView::Interactive);
    CHECK(headTable->horizontalHeader()->sectionResizeMode(7) == QHeaderView::Interactive);

    QSettings settings;
    const bool hadPreference = settings.contains(QStringLiteral("fileBrowser/projectOnly"));
    const QVariant previousPreference = settings.value(QStringLiteral("fileBrowser/projectOnly"));
    settings.setValue(QStringLiteral("fileBrowser/projectOnly"), true);

    bool observedPicker = false;
    bool savedProjectOnlyPreferencePreserved = false;
    bool projectAndTargetHeadsVisible = false;
    bool foreignHeadExcluded = false;
    bool incompleteHeadWasDisabled = false;
    bool nonLipSyncHeadWasAvailable = false;
    bool nonLipSyncStatusWasShown = false;
    bool pickerColumnsWereResizable = false;
    bool selectedHeadWasReadOnly = false;
    bool vanillaBackgroundWasAvailable = false;
    bool fidgetCountsWereDerivedFromSet = false;
    bool fullFrameSetWasShown = false;
    int attempts = 0;
    QTimer automation;
    automation.setInterval(20);
    QObject::connect(&automation, &QTimer::timeout, &dialog, [&] {
        QWidget* modal = QApplication::activeModalWidget();
        if (modal == nullptr) return;

        if (modal->objectName() == QStringLiteral("fissionArtResourcePicker")) {
            observedPicker = true;
            auto* table = modal->findChild<QTableWidget*>(QStringLiteral("fissionArtResourcePickerTable"));
            auto* select = modal->findChild<QPushButton*>(QStringLiteral("selectFissionArtResourceButton"));
            if (table == nullptr || select == nullptr) {
                if (++attempts > 200) {
                    modal->close();
                    automation.stop();
                }
                return;
            }
            savedProjectOnlyPreferencePreserved = settings.value(QStringLiteral("fileBrowser/projectOnly")).toBool();
            pickerColumnsWereResizable = table->horizontalHeader()->sectionResizeMode(0) == QHeaderView::Interactive
                && table->horizontalHeader()->sectionResizeMode(5) == QHeaderView::Interactive;
            const int vaultRow = tableRowForName(table, QStringLiteral("vault_head"));
            const int projectRow = tableRowForName(table, QStringLiteral("project_head"));
            const int incompleteRow = tableRowForName(table, QStringLiteral("incomplete_head"));
            const int sonoraRow = tableRowForName(table, QStringLiteral("sonora_head"));
            const int foreignRow = tableRowForName(table, QStringLiteral("foreign_head"));
            if (sonoraRow >= 0) {
                auto* details = modal->findChild<QLabel*>(QStringLiteral("fissionArtResourceDetails"));
                table->selectRow(sonoraRow);
                nonLipSyncHeadWasAvailable = !table->item(sonoraRow, 5)->text().contains(QStringLiteral("incomplete"), Qt::CaseInsensitive)
                    && select->isEnabled();
                nonLipSyncStatusWasShown = details != nullptr
                    && details->text().contains(QStringLiteral("No lip-sync"), Qt::CaseInsensitive);
            }
            projectAndTargetHeadsVisible = vaultRow >= 0 && projectRow >= 0;
            foreignHeadExcluded = foreignRow < 0;
            if (incompleteRow >= 0) {
                table->selectRow(incompleteRow);
                incompleteHeadWasDisabled = !select->isEnabled();
            }
            if (vaultRow >= 0) {
                fullFrameSetWasShown = table->item(vaultRow, 5)->text().startsWith(QStringLiteral("19"));
                table->selectRow(vaultRow);
                select->click();
            } else if (++attempts > 200) {
                modal->close();
                automation.stop();
            }
            return;
        }

        if (modal->objectName() == QStringLiteral("editFissionHeadDialog")) {
            auto* name = modal->findChild<QLineEdit*>(QStringLiteral("fissionHeadAssetName"));
            auto* good = modal->findChild<QSpinBox*>(QStringLiteral("fissionHeadGoodFidgets"));
            auto* neutral = modal->findChild<QSpinBox*>(QStringLiteral("fissionHeadNeutralFidgets"));
            auto* bad = modal->findChild<QSpinBox*>(QStringLiteral("fissionHeadBadFidgets"));
            auto* background = modal->findChild<QComboBox*>(QStringLiteral("fissionHeadStaticBackground"));
            auto* buttons = modal->findChild<QDialogButtonBox*>();
            if (!name || !good || !neutral || !bad || !background || !buttons) {
                if (++attempts > 200) {
                    modal->close();
                    automation.stop();
                }
                return;
            }
            selectedHeadWasReadOnly = name->isReadOnly() && name->text() == QStringLiteral("vault_head");
            vanillaBackgroundWasAvailable = background->findData(QStringLiteral("vault_default")) >= 0;
            fidgetCountsWereDerivedFromSet = good->value() == 3 && neutral->value() == 2 && bad->value() == 1;
            buttons->button(QDialogButtonBox::Save)->click();
            automation.stop();
            return;
        }

        if (++attempts > 200) {
            if (auto* unexpected = qobject_cast<QDialog*>(modal)) unexpected->reject();
            automation.stop();
        }
    });
    automation.start();
    addHead->click();
    automation.stop();

    if (hadPreference) settings.setValue(QStringLiteral("fileBrowser/projectOnly"), previousPreference);
    else settings.remove(QStringLiteral("fileBrowser/projectOnly"));

    CHECK(settings.value(QStringLiteral("fileBrowser/projectOnly")).toBool() == (hadPreference ? previousPreference.toBool() : false));
    CHECK(observedPicker);
    CHECK(savedProjectOnlyPreferencePreserved);
    CHECK(projectAndTargetHeadsVisible);
    CHECK(foreignHeadExcluded);
    CHECK(incompleteHeadWasDisabled);
    CHECK(nonLipSyncHeadWasAvailable);
    CHECK(nonLipSyncStatusWasShown);
    CHECK(pickerColumnsWereResizable);
    CHECK(selectedHeadWasReadOnly);
    CHECK(vanillaBackgroundWasAvailable);
    CHECK(fidgetCountsWereDerivedFromSet);
    CHECK(fullFrameSetWasShown);
    REQUIRE(headTable->rowCount() == 1);
    CHECK(headTable->item(0, 0)->text() == QStringLiteral("vault_head"));
    CHECK(headTable->item(0, 2)->text() == QStringLiteral("3"));
    CHECK(headTable->item(0, 3)->text() == QStringLiteral("2"));
    CHECK(headTable->item(0, 4)->text() == QStringLiteral("1"));
    const auto notCopied = projectModel.workspace().resolveContentPath("art/heads/vault_headgv.frm");
    REQUIRE(notCopied.has_value());
    CHECK_FALSE(std::filesystem::exists(*notCopied));

    auto* addBackground = dialog.findChild<QPushButton*>(QStringLiteral("addFissionBackgroundButton"));
    REQUIRE(addBackground != nullptr);
    bool backgroundListPickerObserved = false;
    int backgroundAttempts = 0;
    QTimer backgroundAutomation;
    backgroundAutomation.setInterval(20);
    QObject::connect(&backgroundAutomation, &QTimer::timeout, &dialog, [&] {
        QWidget* modal = QApplication::activeModalWidget();
        if (modal == nullptr || modal->objectName() != QStringLiteral("fissionArtResourcePicker")) {
            if (++backgroundAttempts > 200) backgroundAutomation.stop();
            return;
        }
        backgroundListPickerObserved = true;
        auto* table = modal->findChild<QTableWidget*>(QStringLiteral("fissionArtResourcePickerTable"));
        auto* select = modal->findChild<QPushButton*>(QStringLiteral("selectFissionArtResourceButton"));
        if (table == nullptr || select == nullptr) {
            if (++backgroundAttempts > 200) {
                modal->close();
                backgroundAutomation.stop();
            }
            return;
        }
        const int row = tableRowForName(table, QStringLiteral("vault_default"));
        if (row >= 0) {
            table->selectRow(row);
            select->click();
            backgroundAutomation.stop();
        } else if (++backgroundAttempts > 200) {
            modal->close();
            backgroundAutomation.stop();
        }
    });
    backgroundAutomation.start();
    addBackground->click();
    backgroundAutomation.stop();
    CHECK(backgroundListPickerObserved);
    REQUIRE(backgroundTable->rowCount() == 1);
    CHECK(backgroundTable->item(0, 0)->text() == QStringLiteral("vault_default"));
}

TEST_CASE("FISSION NPC presentation imports complete mounted head sets and single background FRMs",
    "[qt][project][fission][game-content][npc-presentation][art-import]")
{
    QTemporaryDir temporary;
    REQUIRE(temporary.isValid());
    const std::filesystem::path tempRoot(temporary.path().toStdString());
    const std::filesystem::path workspaceRoot = tempRoot / "NpcMountedImportProject";
    project::Project projectModel = project::Project::create(makeDescriptor(), workspaceRoot);
    std::string error;
    REQUIRE(projectModel.createWorkspace(&error));

    const std::filesystem::path targetRoot = tempRoot / "TargetData";
    std::filesystem::create_directories(targetRoot);
    const std::filesystem::path externalRoot = tempRoot / "SonoraReference";
    writeTextFile(externalRoot / "art/heads/heads.lst", "foreign_head\n");
    writeHeadArtSet(externalRoot / "art/heads", "foreign_head",
        { "gf1", "gf2", "gf3", "nf1", "nf2", "bf1", "bf7" });
    writeTextFile(externalRoot / "art/backgrnd/backgrnd.lst", "foreign_background.frm\n");
    writeTextFile(externalRoot / "art/backgrnd/foreign_background.frm", "foreign background FRM bytes");

    auto resources = std::make_shared<resource::GameResources>();
    resources->files().addDataPath(targetRoot);
    resources->files().addDataPath(workspaceRoot);
    resource::ExternalResourceSourceManager externalSources;
    const auto mounted = externalSources.mount(externalRoot, "sonora-test", "Sonora Reference", &error);
    REQUIRE(mounted.has_value());

    project::FissionGameContentProject content;
    FissionGameContentProjectDialog dialog(
        projectModel, content, *resources, FissionGameContentProjectDialog::Page::NpcPresentation);
    dialog.setMountedResourceContext(resources, &externalSources);
    auto* importHead = dialog.findChild<QPushButton*>(QStringLiteral("importFissionHeadSetMountedButton"));
    auto* headTable = dialog.findChild<QTableWidget*>(QStringLiteral("fissionHeadTable"));
    auto* importBackground = dialog.findChild<QPushButton*>(QStringLiteral("importFissionBackgroundMountedButton"));
    auto* backgroundTable = dialog.findChild<QTableWidget*>(QStringLiteral("fissionBackgroundTable"));
    REQUIRE(importHead != nullptr);
    REQUIRE(headTable != nullptr);
    REQUIRE(importBackground != nullptr);
    REQUIRE(backgroundTable != nullptr);

    bool headSetPickerObserved = false;
    bool externalHeadSetAvailable = false;
    int headAttempts = 0;
    QTimer headAutomation;
    headAutomation.setInterval(20);
    QObject::connect(&headAutomation, &QTimer::timeout, &dialog, [&] {
        QWidget* modal = QApplication::activeModalWidget();
        if (modal == nullptr || modal->objectName() != QStringLiteral("fissionArtResourcePicker")) {
            if (++headAttempts > 200) headAutomation.stop();
            return;
        }
        headSetPickerObserved = true;
        auto* table = modal->findChild<QTableWidget*>(QStringLiteral("fissionArtResourcePickerTable"));
        auto* select = modal->findChild<QPushButton*>(QStringLiteral("selectFissionArtResourceButton"));
        if (!table || !select) {
            if (++headAttempts > 200) {
                modal->close();
                headAutomation.stop();
            }
            return;
        }
        const int row = tableRowForName(table, QStringLiteral("foreign_head"));
        externalHeadSetAvailable = row >= 0
            && table->item(row, 5)->text().startsWith(QStringLiteral("19"));
        if (row >= 0) {
            table->selectRow(row);
            select->click();
            headAutomation.stop();
        } else if (++headAttempts > 200) {
            modal->close();
            headAutomation.stop();
        }
    });
    headAutomation.start();
    importHead->click();
    headAutomation.stop();

    CHECK(headSetPickerObserved);
    CHECK(externalHeadSetAvailable);
    REQUIRE(headTable->rowCount() == 1);
    CHECK(headTable->item(0, 0)->text() == QStringLiteral("foreign_head"));
    CHECK(headTable->item(0, 2)->text() == QStringLiteral("3"));
    CHECK(headTable->item(0, 3)->text() == QStringLiteral("2"));
    CHECK(headTable->item(0, 4)->text() == QStringLiteral("1"));
    for (const auto suffix : { "gv", "gf0", "gn", "ng", "nf0", "nb", "bn", "bf0", "bv", "gp", "np", "bp", "gf1", "gf2", "gf3", "nf1", "nf2", "bf1", "bf7" }) {
        const auto imported = projectModel.workspace().resolveContentPath(
            std::string("art/heads/foreign_head") + suffix + ".frm");
        REQUIRE(imported.has_value());
        CHECK(std::filesystem::is_regular_file(*imported));
    }
    CHECK(std::filesystem::is_regular_file(externalRoot / "art/heads/foreign_headgv.frm"));

    bool backgroundPickerObserved = false;
    QTimer backgroundAutomation;
    backgroundAutomation.setInterval(20);
    QObject::connect(&backgroundAutomation, &QTimer::timeout, &dialog, [&] {
        QWidget* modal = QApplication::activeModalWidget();
        if (modal == nullptr || modal->objectName() != QStringLiteral("fissionArtResourcePicker")) return;
        backgroundPickerObserved = true;
        auto* table = modal->findChild<QTableWidget*>(QStringLiteral("fissionArtResourcePickerTable"));
        auto* select = modal->findChild<QPushButton*>(QStringLiteral("selectFissionArtResourceButton"));
        if (!table || !select) {
            modal->close();
            backgroundAutomation.stop();
            return;
        }
        const int row = tableRowForName(table, QStringLiteral("foreign_background"));
        if (row >= 0) {
            table->selectRow(row);
            select->click();
            backgroundAutomation.stop();
        } else {
            modal->close();
            backgroundAutomation.stop();
        }
    });
    backgroundAutomation.start();
    importBackground->click();
    backgroundAutomation.stop();

    CHECK(backgroundPickerObserved);
    REQUIRE(backgroundTable->rowCount() == 1);
    CHECK(backgroundTable->item(0, 0)->text() == QStringLiteral("foreign_background"));
    const auto importedBackground = projectModel.workspace().resolveContentPath("art/backgrnd/foreign_background.frm");
    REQUIRE(importedBackground.has_value());
    CHECK(std::filesystem::is_regular_file(*importedBackground));
    CHECK(std::filesystem::is_regular_file(externalRoot / "art/backgrnd/foreign_background.frm"));
}
