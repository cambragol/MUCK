#include <catch2/catch_test_macros.hpp>

#include "ui/dialogs/FissionScriptProjectDialog.h"
#include "project/FissionScriptProject.h"

#include <filesystem>
#include <fstream>

#include <QApplication>
#include <QDialog>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QTemporaryDir>
#include <QTimer>
#include <QTreeWidget>

using namespace geck;

namespace {

project::ProjectDescriptor makeDescriptor()
{
    project::ProjectDescriptor descriptor;
    descriptor.projectId = "123e4567-e89b-42d3-a456-426614174000";
    descriptor.displayName = "Script Test Mod";
    descriptor.internalName = "script_test";
    descriptor.target = project::TargetProfileId::FissionFallout2;
    return descriptor;
}

void saveDialog(FissionScriptProjectDialog& dialog)
{
    auto* button = dialog.findChild<QPushButton*>(QStringLiteral("saveFissionScriptProjectButton"));
    REQUIRE(button != nullptr);
    button->click();
    CHECK(dialog.result() == QDialog::Accepted);
}

} // namespace

TEST_CASE("FISSION script project dialog creates and edits project script registrations", "[qt][project][fission][scripts]")
{
    QTemporaryDir temporary;
    REQUIRE(temporary.isValid());

    const std::filesystem::path workspaceRoot =
        std::filesystem::path(temporary.path().toStdString()) / "ScriptTestProject";
    project::Project project = project::Project::create(makeDescriptor(), workspaceRoot);
    std::string error;
    REQUIRE(project.createWorkspace(&error));

    FissionScriptProjectDialog dialog(project, {});
    auto* tree = dialog.findChild<QTreeWidget*>(QStringLiteral("fissionScriptProjectTree"));
    auto* newButton = dialog.findChild<QPushButton*>(QStringLiteral("newFissionScriptButton"));
    auto* editButton = dialog.findChild<QPushButton*>(QStringLiteral("editFissionScriptPropertiesButton"));
    auto* editSourceButton = dialog.findChild<QPushButton*>(QStringLiteral("editFissionScriptSourceButton"));
    auto* compileAllButton = dialog.findChild<QPushButton*>(QStringLiteral("compileAllFissionScriptsButton"));
    auto* removeButton = dialog.findChild<QPushButton*>(QStringLiteral("removeFissionScriptButton"));
    REQUIRE(tree != nullptr);
    REQUIRE(newButton != nullptr);
    REQUIRE(editButton != nullptr);
    REQUIRE(editSourceButton != nullptr);
    REQUIRE(compileAllButton != nullptr);
    REQUIRE(removeButton != nullptr);

    CHECK(tree->columnCount() == 6);
    CHECK(tree->topLevelItemCount() == 0);
    CHECK_FALSE(editButton->isEnabled());
    CHECK_FALSE(editSourceButton->isEnabled());
    CHECK_FALSE(compileAllButton->isEnabled());
    CHECK_FALSE(removeButton->isEnabled());
    CHECK_FALSE(dialog.changed());

    bool created = false;
    QTimer::singleShot(0, [&created] {
        auto* properties = QApplication::activeModalWidget();
        if (properties == nullptr) return;
        auto* name = properties->findChild<QLineEdit*>(QStringLiteral("fissionScriptNameEdit"));
        auto* description = properties->findChild<QLineEdit*>(QStringLiteral("fissionScriptDescriptionEdit"));
        auto* localVars = properties->findChild<QSpinBox*>(QStringLiteral("fissionScriptLocalVarsSpin"));
        auto* save = properties->findChild<QPushButton*>(QStringLiteral("saveFissionScriptPropertiesButton"));
        if (!name || !description || !localVars || !save) return;
        name->setText(QStringLiteral("my_new_script"));
        description->setText(QStringLiteral("Handles the new area."));
        localVars->setValue(4);
        created = true;
        save->click();
    });
    newButton->click();
    CHECK(created);
    REQUIRE(tree->topLevelItemCount() == 1);
    CHECK(tree->topLevelItem(0)->text(0) == QStringLiteral("my_new_script"));
    CHECK(tree->topLevelItem(0)->text(4) == QStringLiteral("Created on Save"));
    CHECK(editButton->isEnabled());
    CHECK(editSourceButton->isEnabled());
    CHECK(compileAllButton->isEnabled());
    CHECK(removeButton->isEnabled());

    bool sourceSaved = false;
    QTimer::singleShot(0, [&sourceSaved] {
        auto* sourceDialog = QApplication::activeModalWidget();
        if (sourceDialog == nullptr) return;
        auto* sourceEditor = sourceDialog->findChild<QPlainTextEdit*>(QStringLiteral("fissionScriptSourceTextEdit"));
        auto* saveSource = sourceDialog->findChild<QPushButton*>(QStringLiteral("saveFissionScriptSourceButton"));
        if (!sourceEditor || !saveSource) return;
        sourceEditor->setPlainText(QStringLiteral("// edited source from the script manager\n"));
        sourceSaved = true;
        saveSource->click();
    });
    editSourceButton->click();
    CHECK(sourceSaved);
    const auto createdSourceRelative = project::fissionScriptSourceRelativePath("my_new_script");
    REQUIRE(createdSourceRelative.has_value());
    const auto createdSourcePath = project.workspace().resolveContentPath(*createdSourceRelative);
    REQUIRE(createdSourcePath.has_value());
    CHECK(std::filesystem::is_regular_file(*createdSourcePath));

    bool edited = false;
    QTimer::singleShot(0, [&edited] {
        auto* properties = QApplication::activeModalWidget();
        if (properties == nullptr) return;
        auto* name = properties->findChild<QLineEdit*>(QStringLiteral("fissionScriptNameEdit"));
        auto* description = properties->findChild<QLineEdit*>(QStringLiteral("fissionScriptDescriptionEdit"));
        auto* localVars = properties->findChild<QSpinBox*>(QStringLiteral("fissionScriptLocalVarsSpin"));
        auto* save = properties->findChild<QPushButton*>(QStringLiteral("saveFissionScriptPropertiesButton"));
        if (!name || !description || !localVars || !save) return;
        CHECK(name->isReadOnly());
        CHECK(name->text() == QStringLiteral("my_new_script"));
        description->setText(QStringLiteral("Updated script description."));
        localVars->setValue(9);
        edited = true;
        save->click();
    });
    editButton->click();
    CHECK(edited);

    CHECK(dialog.changed());
    saveDialog(dialog);
    const auto updated = dialog.takeUpdatedProject();
    REQUIRE(updated.has_value());
    REQUIRE(updated->scripts.size() == 1);
    CHECK(updated->scripts[0].name == "my_new_script");
    CHECK(updated->scripts[0].description == "Updated script description.");
    CHECK(updated->scripts[0].localVarsCount == 9);
}

TEST_CASE("FISSION script project dialog removes a registration without deleting its source", "[qt][project][fission][scripts]")
{
    QTemporaryDir temporary;
    REQUIRE(temporary.isValid());

    const std::filesystem::path workspaceRoot =
        std::filesystem::path(temporary.path().toStdString()) / "ScriptRemoveProject";
    project::Project projectModel = project::Project::create(makeDescriptor(), workspaceRoot);
    std::string error;
    REQUIRE(projectModel.createWorkspace(&error));

    const auto sourceRelative = project::fissionScriptSourceRelativePath("remove_me");
    REQUIRE(sourceRelative.has_value());
    const auto sourcePath = projectModel.workspace().resolveContentPath(*sourceRelative);
    REQUIRE(sourcePath.has_value());
    std::filesystem::create_directories(sourcePath->parent_path());
    {
        std::ofstream source(*sourcePath, std::ios::binary);
        REQUIRE(source.is_open());
        source << "// Existing source remains in the workspace.\n";
        REQUIRE(source.good());
    }

    project::FissionScriptProject initial;
    initial.scripts.push_back({ "remove_me", "A script to remove.", 2 });
    constexpr int vanillaScriptCount = 200;
    FissionScriptProjectDialog dialog(projectModel, initial, vanillaScriptCount);
    auto* tree = dialog.findChild<QTreeWidget*>(QStringLiteral("fissionScriptProjectTree"));
    auto* compileAllButton = dialog.findChild<QPushButton*>(QStringLiteral("compileAllFissionScriptsButton"));
    auto* removeButton = dialog.findChild<QPushButton*>(QStringLiteral("removeFissionScriptButton"));
    REQUIRE(tree != nullptr);
    REQUIRE(compileAllButton != nullptr);
    REQUIRE(removeButton != nullptr);
    REQUIRE(tree->topLevelItemCount() == 1);
    CHECK(compileAllButton->isEnabled());
    const auto programIndex = project::fissionScriptIndex("remove_me", vanillaScriptCount);
    REQUIRE(programIndex.has_value());
    CHECK(tree->topLevelItem(0)->text(1) == QString::number(*programIndex));

    bool confirmed = false;
    QTimer::singleShot(0, [&confirmed] {
        auto* message = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
        if (message == nullptr) return;
        auto* yes = message->button(QMessageBox::Yes);
        if (yes == nullptr) return;
        confirmed = true;
        yes->click();
    });
    removeButton->click();
    CHECK(confirmed);
    CHECK(tree->topLevelItemCount() == 0);
    CHECK_FALSE(compileAllButton->isEnabled());
    saveDialog(dialog);

    const auto updated = dialog.takeUpdatedProject();
    REQUIRE(updated.has_value());
    CHECK(updated->scripts.empty());
    CHECK(std::filesystem::is_regular_file(*sourcePath));
}
