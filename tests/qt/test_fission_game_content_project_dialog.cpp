#include <catch2/catch_test_macros.hpp>

#include "project/Project.h"
#include "resource/GameResources.h"
#include "ui/dialogs/FissionGameContentProjectDialog.h"

#include <QApplication>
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

#include <filesystem>
#include <string>

using namespace geck;

namespace {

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

    CHECK(tabs->count() == 3);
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
