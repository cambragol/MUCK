#include <catch2/catch_test_macros.hpp>

#include "project/Project.h"
#include "resource/GameResources.h"
#include "ui/dialogs/FissionGameContentProjectDialog.h"

#include <QApplication>
#include <QComboBox>
#include <QDialogButtonBox>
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
    project::FissionQuestDefinition quest;
    quest.offset = 23;
    quest.areaName = "MissingArea";
    quest.gvar.modName = projectModel.descriptor().internalName;
    quest.gvar.symbol = "QUEST_STAGE";
    quest.displayThreshold = 1;
    quest.completedThreshold = 4;
    quest.description = "The quest description remains attached to its symbolic GVAR.";
    content.quests.push_back(quest);

    resource::GameResources resources;
    FissionGameContentProjectDialog dialog(
        projectModel, content, resources, FissionGameContentProjectDialog::Page::Quests);

    auto* tabs = dialog.findChild<QTabWidget*>(QStringLiteral("fissionGameContentTabs"));
    auto* gvarTable = dialog.findChild<QTableWidget*>(QStringLiteral("fissionGvarTable"));
    auto* questTable = dialog.findChild<QTableWidget*>(QStringLiteral("fissionQuestTable"));
    auto* editQuest = dialog.findChild<QPushButton*>(QStringLiteral("editFissionQuestButton"));
    auto* findReferences = dialog.findChild<QPushButton*>(QStringLiteral("findFissionGvarReferencesButton"));
    REQUIRE(tabs != nullptr);
    REQUIRE(gvarTable != nullptr);
    REQUIRE(questTable != nullptr);
    REQUIRE(editQuest != nullptr);
    REQUIRE(findReferences != nullptr);

    CHECK(tabs->count() == 2);
    CHECK(tabs->currentIndex() == 1);
    REQUIRE(gvarTable->rowCount() == 1);
    CHECK(gvarTable->item(0, 0)->text() == QStringLiteral("QUEST_STAGE"));
    CHECK_FALSE(findReferences->isEnabled());
    gvarTable->selectRow(0);
    QCoreApplication::processEvents();
    CHECK(findReferences->isEnabled());
    REQUIRE(questTable->rowCount() == 1);
    CHECK(questTable->item(0, 0)->text() == QStringLiteral("23"));
    CHECK(questTable->item(0, 2)->text() == QStringLiteral("MissingArea"));
    CHECK(questTable->item(0, 3)->text().contains(QStringLiteral("QUEST_STAGE")));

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
