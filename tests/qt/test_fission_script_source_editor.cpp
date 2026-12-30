#include <catch2/catch_test_macros.hpp>

#include "project/FissionScriptProject.h"
#include "ui/dialogs/FissionScriptSourceEditorDialog.h"

#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

#include <QPlainTextEdit>
#include <QPushButton>
#include <QMessageBox>
#include <QApplication>
#include <QTimer>
#include <QTemporaryDir>

using namespace geck;

namespace {

project::ProjectDescriptor makeSourceEditorDescriptor()
{
    project::ProjectDescriptor descriptor;
    descriptor.projectId = "123e4567-e89b-42d3-a456-426614174000";
    descriptor.displayName = "Script Source Editor Test";
    descriptor.internalName = "script_source_test";
    descriptor.target = project::TargetProfileId::FissionFallout2;
    return descriptor;
}

std::string readTextFile(const std::filesystem::path& path)
{
    std::ifstream input(path, std::ios::binary);
    return { std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>() };
}

void saveSourceEditor(FissionScriptSourceEditorDialog& dialog)
{
    auto* saveButton = dialog.findChild<QPushButton*>(QStringLiteral("saveFissionScriptSourceButton"));
    REQUIRE(saveButton != nullptr);
    saveButton->click();
    CHECK(dialog.result() == QDialog::Accepted);
}

} // namespace

TEST_CASE("FISSION script source editor loads and saves a project SSL file", "[qt][project][fission][scripts]")
{
    QTemporaryDir temporary;
    REQUIRE(temporary.isValid());

    const std::filesystem::path workspaceRoot =
        std::filesystem::path(temporary.path().toStdString()) / "ScriptSourceProject";
    project::Project project = project::Project::create(makeSourceEditorDescriptor(), workspaceRoot);
    std::string error;
    REQUIRE(project.createWorkspace(&error));

    const auto relativePath = project::fissionScriptSourceRelativePath("source_test");
    REQUIRE(relativePath.has_value());
    const auto sourcePath = project.workspace().resolveContentPath(*relativePath);
    REQUIRE(sourcePath.has_value());
    std::filesystem::create_directories(sourcePath->parent_path());
    {
        std::ofstream source(*sourcePath, std::ios::binary);
        REQUIRE(source.is_open());
        source << "// existing source\nprocedure start begin\nend\n";
        REQUIRE(source.good());
    }

    FissionScriptSourceEditorDialog dialog(project, "source_test");
    auto* editor = dialog.findChild<QPlainTextEdit*>(QStringLiteral("fissionScriptSourceTextEdit"));
    REQUIRE(editor != nullptr);
    CHECK(editor->toPlainText().startsWith(QStringLiteral("// existing source")));

    const QString updatedSource = QStringLiteral(
        "// edited in MUCK\n"
        "procedure start begin\n"
        "    display_msg(\"hello\");\n"
        "end\n");
    editor->setPlainText(updatedSource);
    saveSourceEditor(dialog);

    CHECK(readTextFile(*sourcePath) == updatedSource.toUtf8().toStdString());
}

TEST_CASE("FISSION script source editor creates a missing SSL file only when saved", "[qt][project][fission][scripts]")
{
    QTemporaryDir temporary;
    REQUIRE(temporary.isValid());

    const std::filesystem::path workspaceRoot =
        std::filesystem::path(temporary.path().toStdString()) / "NewScriptSourceProject";
    project::Project project = project::Project::create(makeSourceEditorDescriptor(), workspaceRoot);
    std::string error;
    REQUIRE(project.createWorkspace(&error));

    const auto relativePath = project::fissionScriptSourceRelativePath("new_source");
    REQUIRE(relativePath.has_value());
    const auto sourcePath = project.workspace().resolveContentPath(*relativePath);
    REQUIRE(sourcePath.has_value());
    CHECK_FALSE(std::filesystem::exists(*sourcePath));

    FissionScriptSourceEditorDialog dialog(project, "new_source");
    auto* editor = dialog.findChild<QPlainTextEdit*>(QStringLiteral("fissionScriptSourceTextEdit"));
    REQUIRE(editor != nullptr);
    CHECK(editor->toPlainText().contains(QStringLiteral("new_source.ssl")));
    CHECK_FALSE(std::filesystem::exists(*sourcePath));

    editor->appendPlainText(QStringLiteral("procedure start begin\nend"));
    saveSourceEditor(dialog);

    REQUIRE(std::filesystem::is_regular_file(*sourcePath));
    CHECK(readTextFile(*sourcePath).find("procedure start begin") != std::string::npos);
}

TEST_CASE("FISSION script source editor asks before discarding unsaved changes", "[qt][project][fission][scripts]")
{
    QTemporaryDir temporary;
    REQUIRE(temporary.isValid());

    const std::filesystem::path workspaceRoot =
        std::filesystem::path(temporary.path().toStdString()) / "DiscardScriptSourceProject";
    project::Project project = project::Project::create(makeSourceEditorDescriptor(), workspaceRoot);
    std::string error;
    REQUIRE(project.createWorkspace(&error));

    const auto relativePath = project::fissionScriptSourceRelativePath("discard_src");
    REQUIRE(relativePath.has_value());
    const auto sourcePath = project.workspace().resolveContentPath(*relativePath);
    REQUIRE(sourcePath.has_value());
    std::filesystem::create_directories(sourcePath->parent_path());
    {
        std::ofstream source(*sourcePath, std::ios::binary);
        REQUIRE(source.is_open());
        source << "// original contents\n";
        REQUIRE(source.good());
    }

    FissionScriptSourceEditorDialog dialog(project, "discard_src");
    auto* editor = dialog.findChild<QPlainTextEdit*>(QStringLiteral("fissionScriptSourceTextEdit"));
    REQUIRE(editor != nullptr);
    editor->setPlainText(QStringLiteral("// unsaved replacement\n"));

    QTimer::singleShot(0, [] {
        auto* message = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
        if (message == nullptr) return;
        auto* discard = message->button(QMessageBox::Discard);
        if (discard != nullptr) discard->click();
    });
    dialog.reject();

    CHECK(dialog.result() == QDialog::Rejected);
    CHECK(readTextFile(*sourcePath) == "// original contents\n");
}
