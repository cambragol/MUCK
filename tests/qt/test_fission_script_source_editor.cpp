#include <catch2/catch_test_macros.hpp>

#include "project/FissionScriptProject.h"
#include "ui/FissionScriptCompiler.h"
#include "ui/dialogs/FissionScriptSourceEditorDialog.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

#include <QDialog>
#include <QPlainTextEdit>
#include <QKeyEvent>
#include <QFont>
#include <QTextCursor>
#include <QTextBlock>
#include <QTextLayout>
#include <QWidget>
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


TEST_CASE("FISSION SSL source editor highlights language elements and configures line numbers", "[qt][project][fission][scripts]")
{
    QTemporaryDir temporary;
    REQUIRE(temporary.isValid());

    const std::filesystem::path workspaceRoot =
        std::filesystem::path(temporary.path().toStdString()) / "SslEditorHighlightProject";
    project::Project project = project::Project::create(makeSourceEditorDescriptor(), workspaceRoot);
    std::string error;
    REQUIRE(project.createWorkspace(&error));

    FissionScriptSourceEditorDialog dialog(project, "highlight");
    auto* editor = dialog.findChild<QPlainTextEdit*>(QStringLiteral("fissionScriptSourceTextEdit"));
    auto* gutter = dialog.findChild<QWidget*>(QStringLiteral("fissionScriptLineNumberArea"));
    REQUIRE(editor != nullptr);
    REQUIRE(gutter != nullptr);
    editor->setPlainText(QStringLiteral(
        "procedure start begin\n"
        "    int count = 42;\n"
        "    display_msg(\"hello\"); // note\n"));
    CHECK(gutter->sizeHint().width() > 0);
    CHECK(editor->extraSelections().size() == 1);

    const QTextBlock firstLine = editor->document()->firstBlock();
    REQUIRE(firstLine.isValid());
    const auto firstFormats = firstLine.layout()->formats();
    const auto keyword = std::find_if(firstFormats.begin(), firstFormats.end(), [](const QTextLayout::FormatRange& range) {
        return range.start == 0 && range.length == 9;
    });
    REQUIRE(keyword != firstFormats.end());
    CHECK(keyword->format.fontWeight() == QFont::Bold);

    const QTextBlock thirdLine = firstLine.next().next();
    REQUIRE(thirdLine.isValid());
    const auto thirdFormats = thirdLine.layout()->formats();
    const int stringStart = thirdLine.text().indexOf(QStringLiteral("\"hello\""));
    const int commentStart = thirdLine.text().indexOf(QStringLiteral("//"));
    const auto string = std::find_if(thirdFormats.begin(), thirdFormats.end(), [stringStart](const QTextLayout::FormatRange& range) {
        return range.start == stringStart && range.length == 7;
    });
    const auto comment = std::find_if(thirdFormats.begin(), thirdFormats.end(), [commentStart](const QTextLayout::FormatRange& range) {
        return range.start == commentStart && range.format.fontItalic();
    });
    CHECK(string != thirdFormats.end());
    CHECK(comment != thirdFormats.end());

    QTextCursor cursor(thirdLine);
    cursor.movePosition(QTextCursor::EndOfBlock);
    editor->setTextCursor(cursor);
    REQUIRE(editor->extraSelections().size() == 1);
    CHECK(editor->extraSelections().front().cursor.blockNumber() == thirdLine.blockNumber());
}

TEST_CASE("FISSION SSL source editor auto-indents and inserts spaces for Tab", "[qt][project][fission][scripts]")
{
    QTemporaryDir temporary;
    REQUIRE(temporary.isValid());

    const std::filesystem::path workspaceRoot =
        std::filesystem::path(temporary.path().toStdString()) / "SslEditorIndentProject";
    project::Project project = project::Project::create(makeSourceEditorDescriptor(), workspaceRoot);
    std::string error;
    REQUIRE(project.createWorkspace(&error));

    FissionScriptSourceEditorDialog dialog(project, "indent_test");
    auto* editor = dialog.findChild<QPlainTextEdit*>(QStringLiteral("fissionScriptSourceTextEdit"));
    REQUIRE(editor != nullptr);
    editor->setPlainText(QStringLiteral("procedure start begin"));
    QTextCursor cursor = editor->textCursor();
    cursor.movePosition(QTextCursor::End);
    editor->setTextCursor(cursor);

    QKeyEvent enter(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
    QApplication::sendEvent(editor, &enter);
    CHECK(editor->toPlainText() == QStringLiteral("procedure start begin\n    "));

    QKeyEvent tab(QEvent::KeyPress, Qt::Key_Tab, Qt::NoModifier);
    QApplication::sendEvent(editor, &tab);
    CHECK(editor->toPlainText() == QStringLiteral("procedure start begin\n        "));
}


TEST_CASE("FISSION SSL compiler builds project scripts and preserves existing bytecode on failure", "[qt][project][fission][scripts][compiler]")
{
    QTemporaryDir temporary;
    REQUIRE(temporary.isValid());

    const std::filesystem::path workspaceRoot =
        std::filesystem::path(temporary.path().toStdString()) / "SslCompilerProject";
    project::Project project = project::Project::create(makeSourceEditorDescriptor(), workspaceRoot);
    std::string error;
    REQUIRE(project.createWorkspace(&error));

    const auto sourceRelative = project::fissionScriptSourceRelativePath("compile_test");
    const auto programRelative = project::fissionScriptProgramRelativePath("compile_test");
    REQUIRE(sourceRelative.has_value());
    REQUIRE(programRelative.has_value());
    const auto sourcePath = project.workspace().resolveContentPath(*sourceRelative);
    const auto programPath = project.workspace().resolveContentPath(*programRelative);
    REQUIRE(sourcePath.has_value());
    REQUIRE(programPath.has_value());
    std::filesystem::create_directories(sourcePath->parent_path());

    {
        std::ofstream source(*sourcePath, std::ios::binary);
        REQUIRE(source.is_open());
        source << "procedure start begin\nend\n";
        REQUIRE(source.good());
    }

    const auto compiled = FissionScriptCompiler::compile(project, "compile_test");
    INFO(compiled.output);
    INFO(compiled.error);
    REQUIRE(compiled.success);
    REQUIRE(std::filesystem::is_regular_file(*programPath));
    const std::string originalBytecode = readTextFile(*programPath);
    REQUIRE_FALSE(originalBytecode.empty());

    {
        std::ofstream source(*sourcePath, std::ios::binary | std::ios::trunc);
        REQUIRE(source.is_open());
        source << "procedure start begin\n    this is not valid SSL;\nend\n";
        REQUIRE(source.good());
    }

    const auto failed = FissionScriptCompiler::compile(project, "compile_test");
    CHECK_FALSE(failed.success);
    const auto errorDiagnostic = std::find_if(failed.diagnostics.begin(), failed.diagnostics.end(),
        [](const FissionScriptDiagnostic& diagnostic) {
            return diagnostic.severity == FissionScriptDiagnosticSeverity::Error;
        });
    REQUIRE(errorDiagnostic != failed.diagnostics.end());
    CHECK(errorDiagnostic->scriptName == "compile_test");
    CHECK(errorDiagnostic->line == 2);
    CHECK(readTextFile(*programPath) == originalBytecode);
}

TEST_CASE("FISSION SSL source editor compiles from its Compile button", "[qt][project][fission][scripts][compiler]")
{
    QTemporaryDir temporary;
    REQUIRE(temporary.isValid());

    const std::filesystem::path workspaceRoot =
        std::filesystem::path(temporary.path().toStdString()) / "SslCompilerUiProject";
    project::Project project = project::Project::create(makeSourceEditorDescriptor(), workspaceRoot);
    std::string error;
    REQUIRE(project.createWorkspace(&error));

    const auto sourceRelative = project::fissionScriptSourceRelativePath("comp_ui_test");
    const auto programRelative = project::fissionScriptProgramRelativePath("comp_ui_test");
    REQUIRE(sourceRelative.has_value());
    REQUIRE(programRelative.has_value());
    const auto sourcePath = project.workspace().resolveContentPath(*sourceRelative);
    const auto programPath = project.workspace().resolveContentPath(*programRelative);
    REQUIRE(sourcePath.has_value());
    REQUIRE(programPath.has_value());
    std::filesystem::create_directories(sourcePath->parent_path());

    {
        std::ofstream source(*sourcePath, std::ios::binary);
        REQUIRE(source.is_open());
        source << "procedure start begin\nend\n";
        REQUIRE(source.good());
    }

    FissionScriptSourceEditorDialog dialog(project, "comp_ui_test");
    auto* compileButton =
        dialog.findChild<QPushButton*>(QStringLiteral("compileFissionScriptSourceButton"));
    REQUIRE(compileButton != nullptr);
    CHECK(compileButton->isEnabled());

    bool outputChanged = false;
    QObject::connect(&dialog, &FissionScriptSourceEditorDialog::compiledOutputChanged,
        [&outputChanged] {
            outputChanged = true;
        });

    QTimer::singleShot(0, [] {
        auto* modal = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if (modal != nullptr) {
            modal->accept();
        }
    });
    compileButton->click();

    CHECK(outputChanged);
    REQUIRE(std::filesystem::is_regular_file(*programPath));
    CHECK_FALSE(readTextFile(*programPath).empty());
}
