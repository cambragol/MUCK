#include <catch2/catch_test_macros.hpp>

#include "project/FissionScriptProject.h"
#include "fission/FissionScriptDependencyAnalyzer.h"
#include "fission/FissionScriptDependencyCompatibility.h"
#include "fission/FissionScriptDependencyImportPlan.h"
#include "fission/FissionIds.h"
#include "format/map/MapScript.h"
#include "format/pro/Pro.h"
#include "resource/GameResources.h"
#include "ui/FissionScriptCompiler.h"
#include "ui/FissionScriptDependencyImporter.h"
#include "ui/dialogs/FissionScriptSourceEditorDialog.h"
#include "writer/pro/ProWriter.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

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

TEST_CASE(
    "FISSION SSL import planner does not prepare a plan from incomplete analysis",
    "[qt][project][fission][scripts][dependency][import-plan]")
{
    QTemporaryDir temporary;
    REQUIRE(temporary.isValid());
    const std::filesystem::path workspaceRoot =
        std::filesystem::path(temporary.path().toStdString()) / "IncompleteImportPlanProject";
    project::Project project = project::Project::create(makeSourceEditorDescriptor(), workspaceRoot);
    std::string error;
    REQUIRE(project.createWorkspace(&error));

    fission::FissionScriptDependencyAnalysis analysis;
    analysis.sourceReadable = true;
    analysis.complete = false;
    analysis.preprocessingSucceeded = false;
    fission::FissionScriptTargetCompatibility compatibility;
    compatibility.evaluated = false;
    resource::GameResources source;
    resource::GameResources target;

    const auto plan = fission::FissionScriptDependencyImportPlanner::build(
        analysis, compatibility, source, target, project);
    CHECK_FALSE(plan.previewable);
    CHECK_FALSE(plan.executionReady);
    CHECK(plan.items.empty());
    REQUIRE_FALSE(plan.blockers.empty());
    CHECK(plan.toText().find("Plan generation is read-only") != std::string::npos);
    CHECK_FALSE(std::filesystem::exists(workspaceRoot / "data" / "gvar_script_source_test.txt"));
}

TEST_CASE(
    "FISSION SSL import planner keeps a complete proposal read-only when target registries are unavailable",
    "[qt][project][fission][scripts][dependency][import-plan]")
{
    QTemporaryDir temporary;
    REQUIRE(temporary.isValid());
    const std::filesystem::path workspaceRoot =
        std::filesystem::path(temporary.path().toStdString()) / "ReadOnlyImportPlanProject";
    project::Project project = project::Project::create(makeSourceEditorDescriptor(), workspaceRoot);
    std::string error;
    REQUIRE(project.createWorkspace(&error));

    fission::FissionScriptDependencyAnalysis analysis;
    analysis.sourceFile = "external/ZIHDisk.SSL";
    analysis.sourceReadable = true;
    analysis.complete = true;
    analysis.preprocessingSucceeded = true;
    fission::FissionScriptTargetCompatibility compatibility;
    compatibility.evaluated = true;
    compatibility.prototypeScanComplete = true;
    resource::GameResources source;
    resource::GameResources target;

    const auto plan = fission::FissionScriptDependencyImportPlanner::build(
        analysis, compatibility, source, target, project);
    CHECK(plan.previewable);
    CHECK_FALSE(plan.executionReady);
    CHECK(plan.items.empty());
    CHECK_FALSE(plan.blockers.empty());
    CHECK(plan.toText().find("Execution: blocked; preview only") != std::string::npos);
    CHECK_FALSE(std::filesystem::exists(workspaceRoot / "data" / "gvar_script_source_test.txt"));
    CHECK_FALSE(std::filesystem::exists(workspaceRoot / "scripts" / "ZIHDisk.ssl"));
}


namespace {

fission::FissionScriptDependencyImportPlan makeExecutableImportPlan(
    const project::Project& project,
    const std::filesystem::path& sourceRoot,
    bool validSource)
{
    const std::string scriptName = "import_test";
    const std::string modName = project.descriptor().internalName;
    const std::int64_t sourceGvarIndex = 17;
    const std::int64_t targetGvarIndex = static_cast<std::int64_t>(
        fission::makeGvarIndex(modName, "IMPORTED_TEST"));

    std::filesystem::create_directories(sourceRoot / "headers");
    {
        std::ofstream header(sourceRoot / "headers" / "import_test.h", std::ios::binary);
        header << "#define GVAR_IMPORTED_TEST 17 // source registry index\n";
    }
    {
        std::ofstream source(sourceRoot / "import_test.ssl", std::ios::binary);
        if (validSource) {
            source << "#include \"../headers/import_test.h\"\n"
                   << "procedure start begin\nend\n";
        } else {
            source << "procedure start begin\n    this is not valid SSL;\nend\n";
        }
    }

    fission::FissionScriptDependencyImportPlan plan;
    plan.previewable = true;
    plan.executionReady = true;
    plan.prototypeScanComplete = true;
    plan.scriptName = scriptName;

    fission::FissionScriptImportPlanItem script;
    script.kind = fission::FissionScriptImportPlanItemKind::Script;
    script.identity = scriptName;
    script.localVarsCount = 2;
    script.sourcePath = sourceRoot / "import_test.ssl";
    script.targetPath = "scripts/import_test.ssl";
    script.secondaryTargetPath = *project::fissionScriptListRelativePath(modName);
    script.additionalTargetPaths.push_back(*project::fissionScriptProgramRelativePath(scriptName));
    script.additionalTargetPaths.push_back(std::filesystem::path(".muck") / "fission_script_project.json");
    plan.items.push_back(std::move(script));

    fission::FissionScriptImportPlanItem include;
    include.kind = fission::FissionScriptImportPlanItemKind::IncludeFile;
    include.identity = "import_test.h";
    include.sourcePath = sourceRoot / "headers" / "import_test.h";
    include.targetPath = "headers/import_test.h";
    plan.items.push_back(std::move(include));

    fission::FissionScriptImportPlanItem gvar;
    gvar.kind = fission::FissionScriptImportPlanItemKind::GlobalVariable;
    gvar.identity = "IMPORTED_TEST";
    gvar.sourceValue = sourceGvarIndex;
    gvar.targetValue = targetGvarIndex;
    gvar.initialValue = 0;
    gvar.targetPath = std::filesystem::path("data") / ("gvar_" + modName + ".txt");
    gvar.detail = "Test GVAR registration.";
    plan.items.push_back(std::move(gvar));

    fission::FissionScriptImportPlanItem rewrite;
    rewrite.kind = fission::FissionScriptImportPlanItemKind::SymbolRewrite;
    rewrite.identity = "GVAR_IMPORTED_TEST";
    rewrite.sourcePath = sourceRoot / "headers" / "import_test.h";
    rewrite.targetPath = "headers/import_test.h";
    rewrite.sourceValue = sourceGvarIndex;
    rewrite.targetValue = targetGvarIndex;
    rewrite.sourceLine = 1;
    rewrite.sourceExpression = "17";
    plan.items.push_back(std::move(rewrite));
    return plan;
}

} // namespace

TEST_CASE(
    "FISSION SSL dependency importer stages, compiles and commits an SSL GVAR include closure",
    "[qt][project][fission][scripts][dependency][import]")
{
    QTemporaryDir temporary;
    REQUIRE(temporary.isValid());
    const std::filesystem::path workspaceRoot =
        std::filesystem::path(temporary.path().toStdString()) / "TransactionalImportProject";
    project::Project project = project::Project::create(makeSourceEditorDescriptor(), workspaceRoot);
    std::string error;
    REQUIRE(project.createWorkspace(&error));

    const std::filesystem::path sourceRoot =
        std::filesystem::path(temporary.path().toStdString()) / "ExternalSource";
    const std::filesystem::path gvarRegistryPath = workspaceRoot / "data"
        / ("gvar_" + project.descriptor().internalName + ".txt");
    {
        std::ofstream registry(gvarRegistryPath, std::ios::binary);
        REQUIRE(registry.is_open());
        registry << "EXISTING_GVAR := 7;\n";
    }
    auto plan = makeExecutableImportPlan(project, sourceRoot, true);
    const auto imported = FissionScriptDependencyImporter::execute(plan, project);
    INFO(imported.compilation.output);
    INFO(imported.compilation.error);
    INFO(imported.error);
    REQUIRE(imported.success);

    const auto sourceRelative = project::fissionScriptSourceRelativePath("import_test");
    const auto programRelative = project::fissionScriptProgramRelativePath("import_test");
    const auto listRelative = project::fissionScriptListRelativePath(project.descriptor().internalName);
    REQUIRE(sourceRelative.has_value());
    REQUIRE(programRelative.has_value());
    REQUIRE(listRelative.has_value());
    CHECK(std::filesystem::is_regular_file(workspaceRoot / *sourceRelative));
    CHECK(std::filesystem::is_regular_file(workspaceRoot / *programRelative));
    CHECK(readTextFile(workspaceRoot / "headers" / "import_test.h").find(
        "#define GVAR_IMPORTED_TEST " + std::to_string(fission::makeGvarIndex(
            project.descriptor().internalName, "IMPORTED_TEST"))
        ) != std::string::npos);
    const std::string gvarRegistry = readTextFile(gvarRegistryPath);
    CHECK(gvarRegistry.find("EXISTING_GVAR := 7;") != std::string::npos);
    CHECK(gvarRegistry.find("IMPORTED_TEST := 0;") != std::string::npos);
    const std::string scriptList = readTextFile(workspaceRoot / *listRelative);
    CHECK(scriptList.find("import_test.int") != std::string::npos);
    CHECK(scriptList.find("local_vars=2") != std::string::npos);
    CHECK(readTextFile(workspaceRoot / ".muck" / "fission_script_project.json").find("import_test") != std::string::npos);
}

TEST_CASE(
    "FISSION SSL dependency importer replaces an explicitly selected imported compiled program transactionally",
    "[qt][project][fission][scripts][dependency][import][replace]")
{
    QTemporaryDir temporary;
    REQUIRE(temporary.isValid());
    const std::filesystem::path workspaceRoot =
        std::filesystem::path(temporary.path().toStdString()) / "ReplaceImportedProgramProject";
    project::Project project = project::Project::create(makeSourceEditorDescriptor(), workspaceRoot);
    std::string error;
    REQUIRE(project.createWorkspace(&error));

    const std::filesystem::path sourceRoot =
        std::filesystem::path(temporary.path().toStdString()) / "ExternalSource";
    auto plan = makeExecutableImportPlan(project, sourceRoot, true);
    const std::filesystem::path programPath = workspaceRoot / "scripts" / "import_test.int";
    std::filesystem::create_directories(programPath.parent_path());
    {
        std::ofstream importedProgram(programPath, std::ios::binary);
        REQUIRE(importedProgram.is_open());
        importedProgram << "compiled program copied from the reference game";
    }

    const auto refused = FissionScriptDependencyImporter::execute(plan, project);
    CHECK_FALSE(refused.success);
    CHECK(refused.error.find("already occupied") != std::string::npos);
    CHECK(readTextFile(programPath) == "compiled program copied from the reference game");

    const auto replaced = FissionScriptDependencyImporter::execute(plan, project, {}, true);
    INFO(replaced.compilation.output);
    INFO(replaced.compilation.error);
    INFO(replaced.error);
    REQUIRE(replaced.success);
    CHECK(readTextFile(programPath) != "compiled program copied from the reference game");
    CHECK(std::filesystem::is_regular_file(workspaceRoot / "scripts" / "import_test.ssl"));
    CHECK(std::filesystem::is_regular_file(workspaceRoot / "headers" / "import_test.h"));
}

TEST_CASE(
    "FISSION SSL dependency importer rolls back without touching the project when staging compilation fails",
    "[qt][project][fission][scripts][dependency][import]")
{
    QTemporaryDir temporary;
    REQUIRE(temporary.isValid());
    const std::filesystem::path workspaceRoot =
        std::filesystem::path(temporary.path().toStdString()) / "FailedTransactionalImportProject";
    project::Project project = project::Project::create(makeSourceEditorDescriptor(), workspaceRoot);
    std::string error;
    REQUIRE(project.createWorkspace(&error));

    const std::filesystem::path sourceRoot =
        std::filesystem::path(temporary.path().toStdString()) / "InvalidExternalSource";
    auto plan = makeExecutableImportPlan(project, sourceRoot, false);
    const auto imported = FissionScriptDependencyImporter::execute(plan, project);
    CHECK_FALSE(imported.success);
    CHECK(imported.error.find("failed to compile") != std::string::npos);
    CHECK_FALSE(std::filesystem::exists(workspaceRoot / "scripts" / "import_test.ssl"));
    CHECK_FALSE(std::filesystem::exists(workspaceRoot / "scripts" / "import_test.int"));
    CHECK_FALSE(std::filesystem::exists(workspaceRoot / "headers" / "import_test.h"));
    CHECK_FALSE(std::filesystem::exists(workspaceRoot / "data" / ("gvar_" + project.descriptor().internalName + ".txt")));
    CHECK_FALSE(std::filesystem::exists(workspaceRoot / ".muck" / "fission_script_project.json"));
}

TEST_CASE(
    "FISSION SSL dependency importer rejects a GVAR identity added after planning",
    "[qt][project][fission][scripts][dependency][import]")
{
    QTemporaryDir temporary;
    REQUIRE(temporary.isValid());
    const std::filesystem::path workspaceRoot =
        std::filesystem::path(temporary.path().toStdString()) / "ChangedRegistryProject";
    project::Project project = project::Project::create(makeSourceEditorDescriptor(), workspaceRoot);
    std::string error;
    REQUIRE(project.createWorkspace(&error));

    const std::filesystem::path sourceRoot =
        std::filesystem::path(temporary.path().toStdString()) / "ExternalSource";
    auto plan = makeExecutableImportPlan(project, sourceRoot, true);
    const std::filesystem::path gvarRegistryPath = workspaceRoot / "data"
        / ("gvar_" + project.descriptor().internalName + ".txt");
    {
        std::ofstream registry(gvarRegistryPath, std::ios::binary);
        REQUIRE(registry.is_open());
        registry << "IMPORTED_TEST := 0;\n";
    }

    const auto imported = FissionScriptDependencyImporter::execute(plan, project);
    CHECK_FALSE(imported.success);
    CHECK(imported.error.find("already contains") != std::string::npos);
    CHECK_FALSE(std::filesystem::exists(workspaceRoot / "scripts" / "import_test.ssl"));
    CHECK_FALSE(std::filesystem::exists(workspaceRoot / "scripts" / "import_test.int"));
    CHECK_FALSE(std::filesystem::exists(workspaceRoot / "headers" / "import_test.h"));
    CHECK(readTextFile(gvarRegistryPath) == "IMPORTED_TEST := 0;\n");
    CHECK_FALSE(std::filesystem::exists(workspaceRoot / ".muck" / "fission_script_project.json"));
}

TEST_CASE(
    "FISSION SSL dependency importer rejects a different GVAR identity that takes the planned hash slot",
    "[qt][project][fission][scripts][dependency][import]")
{
    QTemporaryDir temporary;
    REQUIRE(temporary.isValid());
    const std::filesystem::path workspaceRoot =
        std::filesystem::path(temporary.path().toStdString()) / "ChangedGvarSlotProject";
    project::Project project = project::Project::create(makeSourceEditorDescriptor(), workspaceRoot);
    std::string error;
    REQUIRE(project.createWorkspace(&error));

    const std::filesystem::path sourceRoot =
        std::filesystem::path(temporary.path().toStdString()) / "ExternalSource";
    auto plan = makeExecutableImportPlan(project, sourceRoot, true);
    const std::int64_t plannedIndex = static_cast<std::int64_t>(
        fission::makeGvarIndex(project.descriptor().internalName, "IMPORTED_TEST"));
    std::string conflictingSymbol;
    for (int suffix = 0; suffix < 100000 && conflictingSymbol.empty(); ++suffix) {
        const std::string candidate = "COLLISION_" + std::to_string(suffix);
        if (fission::makeGvarIndex(project.descriptor().internalName, candidate)
            == static_cast<std::uint32_t>(plannedIndex)) {
            conflictingSymbol = candidate;
        }
    }
    REQUIRE_FALSE(conflictingSymbol.empty());

    const std::filesystem::path gvarRegistryPath = workspaceRoot / "data"
        / ("gvar_" + project.descriptor().internalName + ".txt");
    {
        std::ofstream registry(gvarRegistryPath, std::ios::binary);
        REQUIRE(registry.is_open());
        registry << conflictingSymbol << " := 0;\n";
    }

    const auto imported = FissionScriptDependencyImporter::execute(plan, project);
    CHECK_FALSE(imported.success);
    CHECK(imported.error.find("hashed slot") != std::string::npos);
    CHECK_FALSE(std::filesystem::exists(workspaceRoot / "scripts" / "import_test.ssl"));
    CHECK_FALSE(std::filesystem::exists(workspaceRoot / "scripts" / "import_test.int"));
    CHECK_FALSE(std::filesystem::exists(workspaceRoot / "headers" / "import_test.h"));
    CHECK(readTextFile(gvarRegistryPath) == conflictingSymbol + " := 0;\n");
    CHECK_FALSE(std::filesystem::exists(workspaceRoot / ".muck" / "fission_script_project.json"));
}

TEST_CASE(
    "FISSION SSL dependency importer refuses PRO plans before writing project files",
    "[qt][project][fission][scripts][dependency][import]")
{
    QTemporaryDir temporary;
    REQUIRE(temporary.isValid());
    const std::filesystem::path workspaceRoot =
        std::filesystem::path(temporary.path().toStdString()) / "BlockedTransactionalImportProject";
    project::Project project = project::Project::create(makeSourceEditorDescriptor(), workspaceRoot);
    std::string error;
    REQUIRE(project.createWorkspace(&error));

    fission::FissionScriptDependencyImportPlan plan;
    plan.previewable = true;
    plan.executionReady = true;
    plan.scriptName = "blocked";
    fission::FissionScriptImportPlanItem prototype;
    prototype.kind = fission::FissionScriptImportPlanItemKind::Prototype;
    prototype.identity = "PID_BLOCKED";
    plan.items.push_back(std::move(prototype));

    const auto imported = FissionScriptDependencyImporter::execute(plan, project);
    CHECK_FALSE(imported.success);
    CHECK(imported.error.find("PRO dependencies") != std::string::npos);
    CHECK_FALSE(std::filesystem::exists(workspaceRoot / "scripts" / "blocked.ssl"));
}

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

TEST_CASE("FISSION script source editor seeds a project copy from mounted SSL source", "[qt][project][fission][scripts]")
{
    QTemporaryDir temporary;
    REQUIRE(temporary.isValid());

    const std::filesystem::path workspaceRoot =
        std::filesystem::path(temporary.path().toStdString()) / "SeededScriptSourceProject";
    project::Project project = project::Project::create(makeSourceEditorDescriptor(), workspaceRoot);
    std::string error;
    REQUIRE(project.createWorkspace(&error));

    const auto relativePath = project::fissionScriptSourceRelativePath("seeded_source");
    REQUIRE(relativePath.has_value());
    const auto sourcePath = project.workspace().resolveContentPath(*relativePath);
    REQUIRE(sourcePath.has_value());
    CHECK_FALSE(std::filesystem::exists(*sourcePath));

    const std::string mountedSource = "// mounted source\nprocedure start begin\nend\n";
    FissionScriptSourceEditorDialog dialog(project, "seeded_source", nullptr, mountedSource);
    auto* editor = dialog.findChild<QPlainTextEdit*>(QStringLiteral("fissionScriptSourceTextEdit"));
    REQUIRE(editor != nullptr);
    CHECK(editor->toPlainText().toUtf8().toStdString() == mountedSource);
    CHECK_FALSE(std::filesystem::exists(*sourcePath));

    editor->appendPlainText(QStringLiteral("// project edit"));
    saveSourceEditor(dialog);
    REQUIRE(std::filesystem::is_regular_file(*sourcePath));
    CHECK(readTextFile(*sourcePath).find("// project edit") != std::string::npos);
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

TEST_CASE("FISSION SSL dependency preprocessing follows active conditional branches and probes resource macros", "[qt][project][fission][scripts][dependency]")
{
    QTemporaryDir temporary;
    REQUIRE(temporary.isValid());

    const std::filesystem::path sourceRoot =
        std::filesystem::path(temporary.path().toStdString()) / "SonoraSource";
    const std::filesystem::path sourcePath = sourceRoot / "scripts" / "dependency_test.ssl";
    const std::filesystem::path headerPath = sourceRoot / "headers" / "resource_ids.h";
    const std::filesystem::path nestedHeaderPath = sourceRoot / "headers" / "shared" / "extra_ids.h";
    std::filesystem::create_directories(sourcePath.parent_path());
    std::filesystem::create_directories(headerPath.parent_path());
    std::filesystem::create_directories(nestedHeaderPath.parent_path());

    {
        std::ofstream header(headerPath, std::ios::binary);
        REQUIRE(header.is_open());
        header << "#define GVAR_ACTIVE 42\n"
                  "#define GVAR_INACTIVE 99\n"
                  "#define GVAR_UNUSED 77\n"
                  "#define UNUSED_RESOURCE_MACRO \\\n"
                  "    GVAR_FROM_MACRO_CONTINUATION\n"
                  "#include \"shared/extra_ids.h\"\n";
        REQUIRE(header.good());
    }
    {
        std::ofstream header(nestedHeaderPath, std::ios::binary);
        REQUIRE(header.is_open());
        header << "#define GVAR_INCLUDED 51\n"
                  "procedure included_helper begin\n"
                  "    global_var(GVAR_INCLUDED);\n"
                  "end\n";
        REQUIRE(header.good());
    }
    {
        std::ofstream source(sourcePath, std::ios::binary);
        REQUIRE(source.is_open());
        source << "#define ENABLED_BRANCH 1\n"
                  "#include \"../headers/resource_ids.h\"\n"
                  "#if 0\n"
                  "#include \"missing_inactive.h\"\n"
                  "#endif\n"
                  "#ifdef ENABLED_BRANCH\n"
                  "procedure start begin\n"
                  "    global_var(GVAR_ACTIVE);\n"
                  "end\n"
                  "#else\n"
                  "procedure start begin\n"
                  "    global_var(GVAR_INACTIVE);\n"
                  "end\n"
                  "#endif\n";
        REQUIRE(source.good());
    }

    const auto raw = fission::FissionScriptDependencyAnalyzer::analyze(sourcePath, sourceRoot);
    REQUIRE(raw.sourceReadable);
    std::vector<std::string> probes;
    for (const auto& dependency : raw.dependencies) {
        probes.push_back(dependency.symbol);
    }
    REQUIRE(std::find(probes.begin(), probes.end(), "GVAR_ACTIVE") != probes.end());
    REQUIRE(std::find(probes.begin(), probes.end(), "GVAR_INCLUDED") != probes.end());
    REQUIRE(std::find(probes.begin(), probes.end(), "GVAR_INACTIVE") != probes.end());
    CHECK(std::find(probes.begin(), probes.end(), "GVAR_FROM_MACRO_CONTINUATION") == probes.end());
    CHECK(std::find(probes.begin(), probes.end(), "PID_from_GVAR") == probes.end());

    const auto preprocessed = FissionScriptCompiler::preprocessForDependencyAnalysis(
        sourcePath, { sourceRoot }, probes);
    INFO(preprocessed.error);
    REQUIRE(preprocessed.success);
    CHECK(preprocessed.output.find("__MUCK_DEPENDENCY_VALUE_") != std::string::npos);
    CHECK(preprocessed.output.find("global_var( 42 )") != std::string::npos);
    CHECK(preprocessed.output.find("global_var( 51 )") != std::string::npos);
    CHECK(preprocessed.output.find("global_var( 99 )") == std::string::npos);

    const auto analysis = fission::FissionScriptDependencyAnalyzer::analyzePreprocessed(
        sourcePath, sourceRoot, {}, probes, preprocessed.output);
    CHECK(analysis.preprocessingSucceeded);
    CHECK(analysis.conditionalCompilationEvaluated);
    CHECK(analysis.complete);
    REQUIRE(analysis.includes.size() == 3);
    CHECK(analysis.includes[0].activityKnown);
    CHECK(analysis.includes[0].active);
    CHECK(analysis.includes[1].activityKnown);
    CHECK(analysis.includes[1].active);
    CHECK(analysis.includes[2].activityKnown);
    CHECK_FALSE(analysis.includes[2].active);
    CHECK(analysis.includes[2].status == fission::FissionScriptInclude::Status::Missing);
    CHECK(analysis.activeFilesVisited == 2);
    REQUIRE(analysis.dependencies.size() == 2);
    const auto activeReference = std::find_if(analysis.dependencies.begin(), analysis.dependencies.end(),
        [](const auto& dependency) { return dependency.symbol == "GVAR_ACTIVE"; });
    REQUIRE(activeReference != analysis.dependencies.end());
    REQUIRE(activeReference->numericValue.has_value());
    CHECK(*activeReference->numericValue == 42);
    CHECK(activeReference->locations.size() == 1);
    CHECK(std::filesystem::equivalent(activeReference->locations.front().file, sourcePath));
    const auto includedReference = std::find_if(analysis.dependencies.begin(), analysis.dependencies.end(),
        [](const auto& dependency) { return dependency.symbol == "GVAR_INCLUDED"; });
    REQUIRE(includedReference != analysis.dependencies.end());
    REQUIRE(includedReference->numericValue.has_value());
    CHECK(*includedReference->numericValue == 51);
    CHECK(includedReference->locations.size() == 1);
    CHECK(std::filesystem::equivalent(includedReference->locations.front().file, nestedHeaderPath));
}

namespace {

void writeDependencyCompatibilityFixture(
    const std::filesystem::path& root,
    const std::string& prototypeBytes,
    int changedGvarDefault = -1)
{
    std::filesystem::create_directories(root / "proto/items");
    {
        std::ofstream list(root / "proto/items/items.lst", std::ios::binary);
        REQUIRE(list.is_open());
        list << "item001.pro\n";
        REQUIRE(list.good());
    }
    {
        std::ofstream proto(root / "proto/items/item001.pro", std::ios::binary);
        REQUIRE(proto.is_open());
        proto << prototypeBytes;
        REQUIRE(proto.good());
    }
    {
        std::ofstream gam(root / "vault13.gam", std::ios::binary);
        REQUIRE(gam.is_open());
        gam << "GAME_GLOBAL_VARS\n";
        for (int index = 0; index < 150; ++index) {
            const int value = index == changedGvarDefault ? 1 : 0;
            gam << index << "=" << value << "\n";
        }
        REQUIRE(gam.good());
    }
}

fission::FissionScriptDependencyAnalysis makeTargetCheckAnalysis()
{
    fission::FissionScriptDependencyAnalysis analysis;
    analysis.sourceReadable = true;
    analysis.complete = true;
    analysis.preprocessingSucceeded = true;

    fission::FissionScriptDependencyReference prototype;
    prototype.symbol = "PID_TEST_ITEM";
    prototype.kind = fission::FissionScriptDependencyKind::Prototype;
    prototype.numericValue = 1;
    analysis.dependencies.push_back(prototype);

    fission::FissionScriptDependencyReference gvar;
    gvar.symbol = "GVAR_TEST_STATE";
    gvar.kind = fission::FissionScriptDependencyKind::GlobalVariable;
    gvar.numericValue = 101;
    analysis.dependencies.push_back(gvar);
    return analysis;
}

std::string scriptNameWithDifferentVanillaOffsets()
{
    for (const std::string candidate : { "scriptdep", "scriptprobe", "targetdep", "sonoradep" }) {
        if (fission::makeScriptIndex(candidate, 0) != fission::makeScriptIndex(candidate, 1)) {
            return candidate;
        }
    }
    return "scriptprobe";
}

void writeScriptRegistryFixture(
    const std::filesystem::path& root,
    int vanillaCount,
    std::string_view scriptName,
    std::string_view programBytes)
{
    std::filesystem::create_directories(root / "scripts");
    {
        std::ofstream vanilla(root / "scripts" / "scripts.lst", std::ios::binary);
        REQUIRE(vanilla.is_open());
        for (int index = 0; index < vanillaCount; ++index) {
            vanilla << "vanilla" << index << ".int\n";
        }
        REQUIRE(vanilla.good());
    }
    {
        std::ofstream list(root / "scripts" / "scripts_sonora.lst", std::ios::binary);
        REQUIRE(list.is_open());
        list << scriptName << ".int # local_vars=0\n";
        REQUIRE(list.good());
    }
    {
        std::ofstream program(root / "scripts" / (std::string(scriptName) + ".int"), std::ios::binary);
        REQUIRE(program.is_open());
        program.write(programBytes.data(), static_cast<std::streamsize>(programBytes.size()));
        REQUIRE(program.good());
    }
}

void writeModProtoFixture(
    const std::filesystem::path& root,
    std::string_view protoBytes,
    std::string_view options = {})
{
    std::filesystem::create_directories(root / "proto/items");
    {
        std::ofstream list(root / "proto/items/items_sonora.lst", std::ios::binary);
        REQUIRE(list.is_open());
        list << "holodisk";
        if (!options.empty()) {
            list << " " << options;
        }
        list << "\n";
        REQUIRE(list.good());
    }
    {
        std::ofstream proto(root / "proto/items/holodisk.pro", std::ios::binary);
        REQUIRE(proto.is_open());
        proto.write(protoBytes.data(), static_cast<std::streamsize>(protoBytes.size()));
        REQUIRE(proto.good());
    }
}

void writeModGvarFixture(const std::filesystem::path& root, std::string_view symbol)
{
    std::ofstream list(root / "gvar_sonora.txt", std::ios::binary);
    REQUIRE(list.is_open());
    list << symbol << " = 0\n";
    REQUIRE(list.good());
}

void writeModAiFixture(const std::filesystem::path& root, int aggression)
{
    {
        std::ofstream vanilla(root / "ai.txt", std::ios::binary);
        REQUIRE(vanilla.is_open());
        REQUIRE(vanilla.good());
    }
    std::ofstream list(root / "ai_sonora.txt", std::ios::binary);
    REQUIRE(list.is_open());
    list << "[Test Packet]\n"
         << "max_dist = 0\n"
         << "min_to_hit = 0\n"
         << "min_hp = 0\n"
         << "aggression = " << aggression << "\n"
         << "secondary_freq = 0\n"
         << "called_freq = 0\n"
         << "font = 0\n"
         << "color = 0\n"
         << "outline_color = 0\n"
         << "chance = 0\n"
         << "run_start = 0\n"
         << "run_end = 0\n"
         << "move_start = 0\n"
         << "move_end = 0\n"
         << "attack_start = 0\n"
         << "attack_end = 0\n"
         << "miss_start = 0\n"
         << "miss_end = 0\n"
         << "hit_head_start = 0\n"
         << "hit_head_end = 0\n"
         << "hit_left_arm_start = 0\n"
         << "hit_left_arm_end = 0\n"
         << "hit_right_arm_start = 0\n"
         << "hit_right_arm_end = 0\n"
         << "hit_torso_start = 0\n"
         << "hit_torso_end = 0\n"
         << "hit_right_leg_start = 0\n"
         << "hit_right_leg_end = 0\n"
         << "hit_left_leg_start = 0\n"
         << "hit_left_leg_end = 0\n"
         << "hit_eyes_start = 0\n"
         << "hit_eyes_end = 0\n"
         << "hit_groin_start = 0\n"
         << "hit_groin_end = 0\n"
         << "disposition = aggressive\n"
         << "run_away_mode = none\n"
         << "area_attack_mode = none\n"
         << "best_weapon = ranged\n"
         << "distance = charge\n";
    REQUIRE(list.good());
}

void writeMapRegistryFixture(
    const std::filesystem::path& root,
    const std::vector<std::pair<std::string, std::string>>& maps)
{
    std::filesystem::create_directories(root / "maps");
    std::ofstream list(root / "maps_sonora.txt", std::ios::binary);
    REQUIRE(list.is_open());
    for (std::size_t index = 0; index < maps.size(); ++index) {
        list << "[Map " << index << "]\n"
             << "lookup_name = " << maps[index].first << "\n"
             << "map_name = " << maps[index].second << "\n";
        std::ofstream map(root / "maps" / (maps[index].second + ".map"), std::ios::binary);
        REQUIRE(map.is_open());
        map << "map-data:" << maps[index].second;
        REQUIRE(map.good());
    }
    REQUIRE(list.good());
}

void writePrototypeLinkFixture(const std::filesystem::path& root, uint32_t targetWeight)
{
    const auto protoDirectory = root / "proto/items";
    std::filesystem::create_directories(protoDirectory);
    {
        std::ofstream list(protoDirectory / "items.lst", std::ios::binary);
        REQUIRE(list.is_open());
        list << "weapon.pro\n"
             << "ammo.pro\n"
             << "projectile.pro\n"
             << "power_source.pro\n";
        REQUIRE(list.good());
    }

    const auto writeItem = [&](uint32_t id, const std::string& name, Pro::ITEM_TYPE type) {
        const auto path = protoDirectory / name;
        Pro proto(path);
        proto.header.PID = static_cast<int32_t>(Pro::makePid(Pro::OBJECT_TYPE::ITEM, id));
        proto.commonItemData.SID = MapScript::NONE;
        proto.commonItemData.weight = targetWeight;
        proto.setObjectSubtypeId(static_cast<unsigned int>(type));
        if (type == Pro::ITEM_TYPE::MISC) {
            proto.miscData.powerTypePid = -1;
        }
        ProWriter writer;
        writer.openFile(path);
        REQUIRE(writer.write(proto));
    };

    writeItem(1, "weapon.pro", Pro::ITEM_TYPE::WEAPON);
    writeItem(2, "ammo.pro", Pro::ITEM_TYPE::AMMO);
    writeItem(3, "projectile.pro", Pro::ITEM_TYPE::MISC);
    writeItem(4, "power_source.pro", Pro::ITEM_TYPE::MISC);

    const auto weaponPath = protoDirectory / "weapon.pro";
    Pro weapon(weaponPath);
    weapon.header.PID = static_cast<int32_t>(Pro::makePid(Pro::OBJECT_TYPE::ITEM, 1));
    weapon.commonItemData.SID = MapScript::NONE;
    weapon.commonItemData.weight = targetWeight;
    weapon.setObjectSubtypeId(static_cast<unsigned int>(Pro::ITEM_TYPE::WEAPON));
    weapon.weaponData.ammoPID = static_cast<int32_t>(Pro::makePid(Pro::OBJECT_TYPE::ITEM, 2));
    weapon.weaponData.projectilePID = static_cast<int32_t>(Pro::makePid(Pro::OBJECT_TYPE::ITEM, 3));
    {
        ProWriter writer;
        writer.openFile(weaponPath);
        REQUIRE(writer.write(weapon));
    }

    const auto projectilePath = protoDirectory / "projectile.pro";
    Pro projectile(projectilePath);
    projectile.header.PID = static_cast<int32_t>(Pro::makePid(Pro::OBJECT_TYPE::ITEM, 3));
    projectile.commonItemData.SID = MapScript::NONE;
    projectile.commonItemData.weight = targetWeight;
    projectile.setObjectSubtypeId(static_cast<unsigned int>(Pro::ITEM_TYPE::MISC));
    projectile.miscData.powerTypePid = static_cast<int32_t>(Pro::makePid(Pro::OBJECT_TYPE::ITEM, 4));
    {
        ProWriter writer;
        writer.openFile(projectilePath);
        REQUIRE(writer.write(projectile));
    }
}


void writeTilePrototypeScriptFixture(const std::filesystem::path& root)
{
    const auto protoDirectory = root / "proto/tiles";
    std::filesystem::create_directories(protoDirectory);
    {
        std::ofstream list(protoDirectory / "tiles.lst", std::ios::binary);
        REQUIRE(list.is_open());
        list << "test_tile.pro\n";
        REQUIRE(list.good());
    }

    const auto path = protoDirectory / "test_tile.pro";
    Pro tile(path);
    tile.header.PID = static_cast<int32_t>(Pro::makePid(Pro::OBJECT_TYPE::TILE, 1));
    // FISSION stores the raw zero-based scripts.lst program index in TileProto.sid.
    tile.tileData.SID = static_cast<uint32_t>(fission::makeScriptIndex("siddep", 0));
    ProWriter writer;
    writer.openFile(path);
    REQUIRE(writer.write(tile));
}

void writeCritterPrototypeLinkFixture(const std::filesystem::path& root, uint32_t targetWeight)
{
    const auto protoDirectory = root / "proto/critters";
    std::filesystem::create_directories(protoDirectory);
    {
        std::ofstream list(protoDirectory / "critters.lst", std::ios::binary);
        REQUIRE(list.is_open());
        list << "test_critter.pro\n";
        REQUIRE(list.good());
    }

    const auto path = protoDirectory / "test_critter.pro";
    Pro critter(path);
    critter.header.PID = static_cast<int32_t>(Pro::makePid(Pro::OBJECT_TYPE::CRITTER, 1));
    critter.header.FID = 0x01000000;
    critter.commonItemData.SID = MapScript::makeSid(
        MapScript::ScriptType::CRITTER, static_cast<uint32_t>(fission::makeScriptIndex("siddep", 0)));
    critter.commonItemData.weight = targetWeight;
    critter.critterData.headFID = 0xFFFFFFFFu;
    critter.critterData.maxHitPoints = targetWeight;
    critter.critterData.aiPacket = static_cast<uint32_t>(
        fission::makeCombatAiPacketNumber("sonora", "Test Packet"));
    ProWriter writer;
    writer.openFile(path);
    REQUIRE(writer.write(critter));
}

void writePrototypeWithMissingLinkFixture(const std::filesystem::path& root)
{
    const auto protoDirectory = root / "proto/items";
    std::filesystem::create_directories(protoDirectory);
    {
        std::ofstream list(protoDirectory / "items.lst", std::ios::binary);
        REQUIRE(list.is_open());
        list << "weapon.pro\n";
        REQUIRE(list.good());
    }

    const auto path = protoDirectory / "weapon.pro";
    Pro weapon(path);
    weapon.header.PID = static_cast<int32_t>(Pro::makePid(Pro::OBJECT_TYPE::ITEM, 1));
    weapon.commonItemData.SID = MapScript::NONE;
    weapon.setObjectSubtypeId(static_cast<unsigned int>(Pro::ITEM_TYPE::WEAPON));
    weapon.weaponData.ammoPID = static_cast<int32_t>(Pro::makePid(Pro::OBJECT_TYPE::ITEM, 2));
    weapon.weaponData.projectilePID = -1;
    ProWriter writer;
    writer.openFile(path);
    REQUIRE(writer.write(weapon));
}

} // namespace

TEST_CASE("FISSION script target compatibility follows transitive prototype links",
    "[qt][project][fission][scripts][dependency][compatibility]")
{
    QTemporaryDir temporary;
    REQUIRE(temporary.isValid());
    const std::filesystem::path root = temporary.path().toStdString();
    const auto sourceRoot = root / "source";
    const auto targetRoot = root / "target";
    writePrototypeLinkFixture(sourceRoot, 1);
    writePrototypeLinkFixture(targetRoot, 2);
    writeCritterPrototypeLinkFixture(sourceRoot, 1);
    writeCritterPrototypeLinkFixture(targetRoot, 2);
    writeScriptRegistryFixture(sourceRoot, 0, "siddep", "identical-int-program");
    writeScriptRegistryFixture(targetRoot, 0, "siddep", "identical-int-program");
    writeModAiFixture(sourceRoot, 50);
    writeModAiFixture(targetRoot, 50);

    resource::GameResources source;
    resource::GameResources target;
    source.files().addDataPath(sourceRoot);
    target.files().addDataPath(targetRoot);

    fission::FissionScriptDependencyAnalysis analysis;
    analysis.sourceReadable = true;
    analysis.complete = true;
    analysis.preprocessingSucceeded = true;
    fission::FissionScriptDependencyReference prototype;
    prototype.symbol = "PID_TEST_WEAPON";
    prototype.kind = fission::FissionScriptDependencyKind::Prototype;
    prototype.numericValue = Pro::makePid(Pro::OBJECT_TYPE::ITEM, 1);
    analysis.dependencies.push_back(prototype);
    fission::FissionScriptDependencyReference critterReference;
    critterReference.symbol = "PID_TEST_CRITTER";
    critterReference.kind = fission::FissionScriptDependencyKind::Prototype;
    critterReference.numericValue = Pro::makePid(Pro::OBJECT_TYPE::CRITTER, 1);
    analysis.dependencies.push_back(critterReference);

    const auto result = fission::FissionScriptDependencyCompatibilityAnalyzer::analyze(
        analysis, source, target, "targetmod");
    CHECK(result.evaluated);
    CHECK(result.prototypeScanComplete);
    CHECK(result.directDependencyCount == 2);
    CHECK(result.prototypeFilesInspected == 5);
    CHECK(result.transitiveDependencyCount == 5);
    REQUIRE(result.dependencies.size() == 7);
    CHECK(result.count(fission::FissionScriptTargetStatus::Remappable) == 5);
    CHECK(result.count(fission::FissionScriptTargetStatus::Compatible) == 2);

    const auto ammo = std::find_if(result.dependencies.begin(), result.dependencies.end(), [](const auto& dependency) {
        return dependency.transitive && dependency.viaField == "weapon.ammoPID";
    });
    REQUIRE(ammo != result.dependencies.end());
    CHECK(ammo->viaPrototype == "weapon");
    CHECK(ammo->kind == fission::FissionScriptDependencyKind::Prototype);

    const auto projectile = std::find_if(result.dependencies.begin(), result.dependencies.end(), [](const auto& dependency) {
        return dependency.transitive && dependency.viaField == "weapon.projectilePID";
    });
    REQUIRE(projectile != result.dependencies.end());
    CHECK(projectile->viaPrototype == "weapon");

    const auto powerSource = std::find_if(result.dependencies.begin(), result.dependencies.end(), [](const auto& dependency) {
        return dependency.transitive && dependency.viaField == "misc.powerTypePid";
    });
    REQUIRE(powerSource != result.dependencies.end());
    CHECK(powerSource->viaPrototype == "projectile");

    const auto script = std::find_if(result.dependencies.begin(), result.dependencies.end(), [](const auto& dependency) {
        return dependency.transitive && dependency.viaField == "script.SID";
    });
    REQUIRE(script != result.dependencies.end());
    CHECK(script->kind == fission::FissionScriptDependencyKind::Script);
    CHECK(script->status == fission::FissionScriptTargetStatus::Compatible);

    const auto aiPacket = std::find_if(result.dependencies.begin(), result.dependencies.end(), [](const auto& dependency) {
        return dependency.transitive && dependency.viaField == "critter.aiPacket";
    });
    REQUIRE(aiPacket != result.dependencies.end());
    CHECK(aiPacket->kind == fission::FissionScriptDependencyKind::CombatAi);
    CHECK(aiPacket->status == fission::FissionScriptTargetStatus::Compatible);
}

TEST_CASE("FISSION script target compatibility follows a TILE prototype SID",
    "[qt][project][fission][scripts][dependency][compatibility][tile]")
{
    QTemporaryDir temporary;
    REQUIRE(temporary.isValid());
    const std::filesystem::path root = temporary.path().toStdString();
    const auto sourceRoot = root / "source";
    const auto targetRoot = root / "target";
    writeTilePrototypeScriptFixture(sourceRoot);
    writeTilePrototypeScriptFixture(targetRoot);
    writeScriptRegistryFixture(sourceRoot, 0, "siddep", "identical-int-program");
    writeScriptRegistryFixture(targetRoot, 0, "siddep", "identical-int-program");

    resource::GameResources source;
    resource::GameResources target;
    source.files().addDataPath(sourceRoot);
    target.files().addDataPath(targetRoot);

    fission::FissionScriptDependencyAnalysis analysis;
    analysis.sourceReadable = true;
    analysis.complete = true;
    analysis.preprocessingSucceeded = true;
    fission::FissionScriptDependencyReference tileReference;
    tileReference.symbol = "PID_TEST_TILE";
    tileReference.kind = fission::FissionScriptDependencyKind::Prototype;
    tileReference.numericValue = Pro::makePid(Pro::OBJECT_TYPE::TILE, 1);
    analysis.dependencies.push_back(tileReference);

    const auto result = fission::FissionScriptDependencyCompatibilityAnalyzer::analyze(
        analysis, source, target, "targetmod");
    REQUIRE(result.prototypeScanComplete);
    const auto script = std::find_if(result.dependencies.begin(), result.dependencies.end(), [](const auto& dependency) {
        return dependency.transitive && dependency.viaField == "script.SID";
    });
    REQUIRE(script != result.dependencies.end());
    CHECK(script->kind == fission::FissionScriptDependencyKind::Script);
    CHECK(script->status == fission::FissionScriptTargetStatus::Compatible);
}

TEST_CASE("FISSION script target compatibility proposes the incoming SSL for its own PRO SID",
    "[qt][project][fission][scripts][dependency][compatibility]")
{
    QTemporaryDir temporary;
    REQUIRE(temporary.isValid());
    const std::filesystem::path root = temporary.path().toStdString();
    const auto sourceRoot = root / "source";
    const auto targetRoot = root / "target";
    writeCritterPrototypeLinkFixture(sourceRoot, 1);
    writeScriptRegistryFixture(sourceRoot, 0, "siddep", "source-int-program");
    {
        std::ofstream ssl(sourceRoot / "scripts" / "siddep.ssl", std::ios::binary);
        REQUIRE(ssl.is_open());
        ssl << "procedure start begin end\n";
        REQUIRE(ssl.good());
    }
    std::filesystem::create_directories(targetRoot / "scripts");
    {
        std::ofstream vanilla(targetRoot / "scripts" / "scripts.lst", std::ios::binary);
        REQUIRE(vanilla.is_open());
        REQUIRE(vanilla.good());
    }

    resource::GameResources source;
    resource::GameResources target;
    source.files().addDataPath(sourceRoot);
    target.files().addDataPath(targetRoot);

    fission::FissionScriptDependencyAnalysis analysis;
    analysis.sourceFile = sourceRoot / "scripts" / "siddep.ssl";
    analysis.sourceReadable = true;
    analysis.complete = true;
    analysis.preprocessingSucceeded = true;
    fission::FissionScriptDependencyReference critterReference;
    critterReference.symbol = "PID_TEST_CRITTER";
    critterReference.kind = fission::FissionScriptDependencyKind::Prototype;
    critterReference.numericValue = Pro::makePid(Pro::OBJECT_TYPE::CRITTER, 1);
    analysis.dependencies.push_back(critterReference);

    const auto result = fission::FissionScriptDependencyCompatibilityAnalyzer::analyze(
        analysis, source, target, "targetmod");
    REQUIRE(result.prototypeScanComplete);
    const auto script = std::find_if(result.dependencies.begin(), result.dependencies.end(), [](const auto& dependency) {
        return dependency.transitive && dependency.viaField == "script.SID";
    });
    REQUIRE(script != result.dependencies.end());
    CHECK(script->status == fission::FissionScriptTargetStatus::Remappable);
    CHECK(script->targetValue == project::fissionScriptIndex("siddep", 0));
    CHECK(script->detail.find("scripts/scripts_targetmod.lst") != std::string::npos);
    CHECK(script->detail.find("compile the incoming SSL") != std::string::npos);
}

TEST_CASE("FISSION script target compatibility marks an unresolved transitive PRO link incomplete",
    "[qt][project][fission][scripts][dependency][compatibility]")
{
    QTemporaryDir temporary;
    REQUIRE(temporary.isValid());
    const std::filesystem::path root = temporary.path().toStdString();
    const auto sourceRoot = root / "source";
    writePrototypeWithMissingLinkFixture(sourceRoot);

    resource::GameResources source;
    resource::GameResources target;
    source.files().addDataPath(sourceRoot);

    fission::FissionScriptDependencyAnalysis analysis;
    analysis.sourceReadable = true;
    analysis.complete = true;
    analysis.preprocessingSucceeded = true;
    fission::FissionScriptDependencyReference prototype;
    prototype.symbol = "PID_TEST_WEAPON";
    prototype.kind = fission::FissionScriptDependencyKind::Prototype;
    prototype.numericValue = Pro::makePid(Pro::OBJECT_TYPE::ITEM, 1);
    analysis.dependencies.push_back(prototype);

    const auto result = fission::FissionScriptDependencyCompatibilityAnalyzer::analyze(
        analysis, source, target, "targetmod");
    CHECK(result.evaluated);
    CHECK_FALSE(result.prototypeScanComplete);
    CHECK(result.prototypeFilesInspected == 2);
    CHECK(result.transitiveDependencyCount == 1);
    CHECK(result.count(fission::FissionScriptTargetStatus::Remappable) == 1);
    CHECK(result.count(fission::FissionScriptTargetStatus::Unverified) == 1);
    REQUIRE_FALSE(result.warnings.empty());
}

TEST_CASE("FISSION script target compatibility verifies identical prototype and vanilla GVAR data",
    "[qt][project][fission][scripts][dependency][compatibility]")
{
    QTemporaryDir temporary;
    REQUIRE(temporary.isValid());
    const std::filesystem::path root = temporary.path().toStdString();
    const auto sourceRoot = root / "source";
    const auto targetRoot = root / "target";
    writeDependencyCompatibilityFixture(sourceRoot, "same-prototype-data");
    writeDependencyCompatibilityFixture(targetRoot, "same-prototype-data");

    resource::GameResources source;
    resource::GameResources target;
    source.files().addDataPath(sourceRoot);
    target.files().addDataPath(targetRoot);

    const auto result = fission::FissionScriptDependencyCompatibilityAnalyzer::analyze(
        makeTargetCheckAnalysis(), source, target, "targetmod");
    CHECK(result.evaluated);
    CHECK(result.dependencies.size() == 2);
    CHECK(result.count(fission::FissionScriptTargetStatus::Compatible) == 1);
    CHECK(result.count(fission::FissionScriptTargetStatus::Remappable) == 1);
}

TEST_CASE("FISSION script target compatibility does not trust differing numeric resource slots",
    "[qt][project][fission][scripts][dependency][compatibility]")
{
    QTemporaryDir temporary;
    REQUIRE(temporary.isValid());
    const std::filesystem::path root = temporary.path().toStdString();
    const auto sourceRoot = root / "source";
    const auto targetRoot = root / "target";
    writeDependencyCompatibilityFixture(sourceRoot, "source-prototype-data");
    writeDependencyCompatibilityFixture(targetRoot, "different-target-prototype-data", 101);

    resource::GameResources source;
    resource::GameResources target;
    source.files().addDataPath(sourceRoot);
    target.files().addDataPath(targetRoot);

    const auto result = fission::FissionScriptDependencyCompatibilityAnalyzer::analyze(
        makeTargetCheckAnalysis(), source, target, "targetmod");
    CHECK(result.evaluated);
    CHECK(result.dependencies.size() == 2);
    CHECK(result.count(fission::FissionScriptTargetStatus::Remappable) == 2);
    CHECK(result.dependencies[0].targetValue == fission::makeProtoPid("targetmod", "item001", Pro::OBJECT_TYPE::ITEM));
    CHECK(result.dependencies[1].targetValue == static_cast<std::int64_t>(fission::makeGvarIndex("targetmod", "TEST_STATE")));
}

TEST_CASE("FISSION script target compatibility does not propose an occupied same-name target prototype",
    "[qt][project][fission][scripts][dependency][compatibility]")
{
    QTemporaryDir temporary;
    REQUIRE(temporary.isValid());
    const std::filesystem::path root = temporary.path().toStdString();
    const auto sourceRoot = root / "source";
    const auto targetRoot = root / "target";
    std::filesystem::create_directories(sourceRoot / "proto/items");
    std::filesystem::create_directories(targetRoot / "proto/items");
    {
        std::ofstream sourceList(sourceRoot / "proto/items/items.lst", std::ios::binary);
        REQUIRE(sourceList.is_open());
        sourceList << "vaultdiary.pro\n";
        REQUIRE(sourceList.good());
        std::ofstream sourceProto(sourceRoot / "proto/items/vaultdiary.pro", std::ios::binary);
        REQUIRE(sourceProto.is_open());
        sourceProto << "source-sonora-pro";
        REQUIRE(sourceProto.good());
    }
    {
        std::ofstream targetList(targetRoot / "proto/items/items.lst", std::ios::binary);
        REQUIRE(targetList.is_open());
        targetList << "different.pro\n";
        REQUIRE(targetList.good());
        std::ofstream targetProto(targetRoot / "proto/items/different.pro", std::ios::binary);
        REQUIRE(targetProto.is_open());
        targetProto << "fallout-2-base-pro";
        REQUIRE(targetProto.good());
        std::ofstream modList(targetRoot / "proto/items/items_targetmod.lst", std::ios::binary);
        REQUIRE(modList.is_open());
        modList << "vaultdiary\n";
        REQUIRE(modList.good());
        std::ofstream modProto(targetRoot / "proto/items/vaultdiary.pro", std::ios::binary);
        REQUIRE(modProto.is_open());
        modProto << "different-existing-target-pro";
        REQUIRE(modProto.good());
    }

    resource::GameResources source;
    resource::GameResources target;
    source.files().addDataPath(sourceRoot);
    target.files().addDataPath(targetRoot);
    CHECK(target.files().exists("proto/items/vaultdiary.pro"));

    fission::FissionScriptDependencyAnalysis analysis;
    analysis.sourceReadable = true;
    analysis.complete = true;
    analysis.preprocessingSucceeded = true;
    fission::FissionScriptDependencyReference prototype;
    prototype.symbol = "PID_VAULT_DIARY";
    prototype.kind = fission::FissionScriptDependencyKind::Prototype;
    // Fallout prototype list indices are 1-based; zero is invalid and would
    // fail source resolution before the target collision logic is exercised.
    prototype.numericValue = 1;
    analysis.dependencies.push_back(prototype);

    const auto result = fission::FissionScriptDependencyCompatibilityAnalyzer::analyze(
        analysis, source, target, "targetmod");
    REQUIRE(result.dependencies.size() == 1);
    CHECK(result.dependencies.front().status == fission::FissionScriptTargetStatus::Unverified);
    CHECK_FALSE(result.dependencies.front().targetValue.has_value());
    CHECK(result.dependencies.front().detail.find("PRO data must be compared") != std::string::npos);
}

TEST_CASE("FISSION script target compatibility maps an identical program with a different index",
    "[qt][project][fission][scripts][dependency][compatibility]")
{
    QTemporaryDir temporary;
    REQUIRE(temporary.isValid());
    const std::filesystem::path root = temporary.path().toStdString();
    const auto sourceRoot = root / "source";
    const auto targetRoot = root / "target";
    const std::string scriptName = scriptNameWithDifferentVanillaOffsets();
    writeScriptRegistryFixture(sourceRoot, 0, scriptName, "identical-int-program");
    writeScriptRegistryFixture(targetRoot, 1, scriptName, "identical-int-program");

    resource::GameResources source;
    resource::GameResources target;
    source.files().addDataPath(sourceRoot);
    target.files().addDataPath(targetRoot);
    const auto sourceScript = source.fissionScriptByName(scriptName);
    const auto targetScript = target.fissionScriptByName(scriptName);
    REQUIRE(sourceScript.has_value());
    REQUIRE(targetScript.has_value());
    REQUIRE(sourceScript->programAvailable);
    REQUIRE(targetScript->programAvailable);
    REQUIRE(sourceScript->index != targetScript->index);

    fission::FissionScriptDependencyAnalysis analysis;
    analysis.sourceReadable = true;
    analysis.complete = true;
    analysis.preprocessingSucceeded = true;
    fission::FissionScriptDependencyReference script;
    script.symbol = "SCRIPT_TEST_DEPENDENCY";
    script.kind = fission::FissionScriptDependencyKind::Script;
    script.numericValue = sourceScript->index;
    analysis.dependencies.push_back(script);

    const auto result = fission::FissionScriptDependencyCompatibilityAnalyzer::analyze(
        analysis, source, target, "targetmod");
    REQUIRE(result.dependencies.size() == 1);
    CHECK(result.dependencies.front().status == fission::FissionScriptTargetStatus::Remappable);
    CHECK(result.dependencies.front().targetValue == targetScript->index);
}

TEST_CASE("FISSION script target compatibility rejects a same-name script with different bytecode",
    "[qt][project][fission][scripts][dependency][compatibility]")
{
    QTemporaryDir temporary;
    REQUIRE(temporary.isValid());
    const std::filesystem::path root = temporary.path().toStdString();
    const auto sourceRoot = root / "source";
    const auto targetRoot = root / "target";
    const std::string scriptName = scriptNameWithDifferentVanillaOffsets();
    writeScriptRegistryFixture(sourceRoot, 0, scriptName, "source-int-program");
    writeScriptRegistryFixture(targetRoot, 0, scriptName, "different-target-int-program");

    resource::GameResources source;
    resource::GameResources target;
    source.files().addDataPath(sourceRoot);
    target.files().addDataPath(targetRoot);
    const auto sourceScript = source.fissionScriptByName(scriptName);
    REQUIRE(sourceScript.has_value());

    fission::FissionScriptDependencyAnalysis analysis;
    analysis.sourceReadable = true;
    analysis.complete = true;
    analysis.preprocessingSucceeded = true;
    fission::FissionScriptDependencyReference script;
    script.symbol = "SCRIPT_TEST_DEPENDENCY";
    script.kind = fission::FissionScriptDependencyKind::Script;
    script.numericValue = sourceScript->index;
    analysis.dependencies.push_back(script);

    const auto result = fission::FissionScriptDependencyCompatibilityAnalyzer::analyze(
        analysis, source, target, "targetmod");
    REQUIRE(result.dependencies.size() == 1);
    CHECK(result.dependencies.front().status == fission::FissionScriptTargetStatus::Different);
}

TEST_CASE("FISSION script target compatibility remaps maps by lookup name and filename",
    "[qt][project][fission][scripts][dependency][compatibility]")
{
    QTemporaryDir temporary;
    REQUIRE(temporary.isValid());
    const std::filesystem::path root = temporary.path().toStdString();
    const auto sourceRoot = root / "source";
    const auto targetRoot = root / "target";
    std::filesystem::create_directories(sourceRoot);
    std::filesystem::create_directories(targetRoot);
    writeMapRegistryFixture(sourceRoot, {{ "shared_map", "shared" }});
    writeMapRegistryFixture(targetRoot, {{ "other_map", "other" }, { "shared_map", "shared" }});

    resource::GameResources source;
    resource::GameResources target;
    source.files().addDataPath(sourceRoot);
    target.files().addDataPath(targetRoot);
    const auto sourceMap = source.fissionMapByLookupName("shared_map");
    const auto targetMap = target.fissionMapByLookupName("shared_map");
    REQUIRE(sourceMap.has_value());
    REQUIRE(targetMap.has_value());
    REQUIRE(sourceMap->index != targetMap->index);

    fission::FissionScriptDependencyAnalysis analysis;
    analysis.sourceReadable = true;
    analysis.complete = true;
    analysis.preprocessingSucceeded = true;
    fission::FissionScriptDependencyReference map;
    map.symbol = "MAP_SHARED_MAP";
    map.kind = fission::FissionScriptDependencyKind::Map;
    map.numericValue = sourceMap->index;
    analysis.dependencies.push_back(map);

    const auto result = fission::FissionScriptDependencyCompatibilityAnalyzer::analyze(
        analysis, source, target, "targetmod");
    REQUIRE(result.dependencies.size() == 1);
    CHECK(result.dependencies.front().status == fission::FissionScriptTargetStatus::Remappable);
    CHECK(result.dependencies.front().targetValue == targetMap->index);
}

TEST_CASE("FISSION script target compatibility rejects a map with matching names but different map data",
    "[qt][project][fission][scripts][dependency][compatibility]")
{
    QTemporaryDir temporary;
    REQUIRE(temporary.isValid());
    const std::filesystem::path root = temporary.path().toStdString();
    const auto sourceRoot = root / "source";
    const auto targetRoot = root / "target";
    writeMapRegistryFixture(sourceRoot, {{ "shared_map", "shared" }});
    writeMapRegistryFixture(targetRoot, {{ "shared_map", "shared" }});
    {
        std::ofstream targetMap(targetRoot / "maps" / "shared.map", std::ios::binary | std::ios::trunc);
        REQUIRE(targetMap.is_open());
        targetMap << "different-map-data";
        REQUIRE(targetMap.good());
    }

    resource::GameResources source;
    resource::GameResources target;
    source.files().addDataPath(sourceRoot);
    target.files().addDataPath(targetRoot);
    const auto sourceMap = source.fissionMapByLookupName("shared_map");
    REQUIRE(sourceMap.has_value());

    fission::FissionScriptDependencyAnalysis analysis;
    analysis.sourceReadable = true;
    analysis.complete = true;
    analysis.preprocessingSucceeded = true;
    fission::FissionScriptDependencyReference map;
    map.symbol = "MAP_SHARED_MAP";
    map.kind = fission::FissionScriptDependencyKind::Map;
    map.numericValue = sourceMap->index;
    analysis.dependencies.push_back(map);

    const auto result = fission::FissionScriptDependencyCompatibilityAnalyzer::analyze(
        analysis, source, target, "targetmod");
    REQUIRE(result.dependencies.size() == 1);
    CHECK(result.dependencies.front().status == fission::FissionScriptTargetStatus::Different);
}

TEST_CASE("FISSION script target compatibility resolves mod prototypes by identity rather than numeric PID alone",
    "[qt][project][fission][scripts][dependency][compatibility]")
{
    QTemporaryDir temporary;
    REQUIRE(temporary.isValid());
    const std::filesystem::path root = temporary.path().toStdString();
    const auto sourceRoot = root / "source";
    const auto targetRoot = root / "target";
    writeModProtoFixture(sourceRoot, "identical-mod-prototype");
    writeModProtoFixture(targetRoot, "identical-mod-prototype");

    resource::GameResources source;
    resource::GameResources target;
    source.files().addDataPath(sourceRoot);
    target.files().addDataPath(targetRoot);
    const auto sourceEntries = source.fissionPrototypes("sonora");
    REQUIRE(sourceEntries.size() == 1);

    fission::FissionScriptDependencyAnalysis analysis;
    analysis.sourceReadable = true;
    analysis.complete = true;
    analysis.preprocessingSucceeded = true;
    fission::FissionScriptDependencyReference prototype;
    prototype.symbol = "PID_HOLODISK_TEST";
    prototype.kind = fission::FissionScriptDependencyKind::Prototype;
    prototype.numericValue = sourceEntries.front().pid;
    analysis.dependencies.push_back(prototype);

    const auto result = fission::FissionScriptDependencyCompatibilityAnalyzer::analyze(
        analysis, source, target, "targetmod");
    REQUIRE(result.dependencies.size() == 1);
    CHECK(result.dependencies.front().status == fission::FissionScriptTargetStatus::Compatible);
    CHECK(result.dependencies.front().targetValue == sourceEntries.front().pid);
}

TEST_CASE("FISSION script target compatibility compares FISSION prototype overrides",
    "[qt][project][fission][scripts][dependency][compatibility]")
{
    QTemporaryDir temporary;
    REQUIRE(temporary.isValid());
    const std::filesystem::path root = temporary.path().toStdString();
    const auto sourceRoot = root / "source";
    const auto targetRoot = root / "target";
    writeModProtoFixture(sourceRoot, "identical-mod-prototype", "script=1");
    writeModProtoFixture(targetRoot, "identical-mod-prototype", "script=2");

    resource::GameResources source;
    resource::GameResources target;
    source.files().addDataPath(sourceRoot);
    target.files().addDataPath(targetRoot);
    const auto sourceEntries = source.fissionPrototypes("sonora");
    REQUIRE(sourceEntries.size() == 1);

    fission::FissionScriptDependencyAnalysis analysis;
    analysis.sourceReadable = true;
    analysis.complete = true;
    analysis.preprocessingSucceeded = true;
    fission::FissionScriptDependencyReference prototype;
    prototype.symbol = "PID_HOLODISK_TEST";
    prototype.kind = fission::FissionScriptDependencyKind::Prototype;
    prototype.numericValue = sourceEntries.front().pid;
    analysis.dependencies.push_back(prototype);

    const auto result = fission::FissionScriptDependencyCompatibilityAnalyzer::analyze(
        analysis, source, target, "sonora");
    REQUIRE(result.dependencies.size() == 1);
    CHECK(result.dependencies.front().status == fission::FissionScriptTargetStatus::Different);
    CHECK(result.dependencies.front().detail.find("FISSION overrides") != std::string::npos);
}

TEST_CASE("FISSION script target compatibility resolves mod GVARs by symbolic identity",
    "[qt][project][fission][scripts][dependency][compatibility]")
{
    QTemporaryDir temporary;
    REQUIRE(temporary.isValid());
    const std::filesystem::path root = temporary.path().toStdString();
    const auto sourceRoot = root / "source";
    const auto targetRoot = root / "target";
    writeDependencyCompatibilityFixture(sourceRoot, "source-prototype-data");
    writeDependencyCompatibilityFixture(targetRoot, "target-prototype-data");
    writeModGvarFixture(sourceRoot, "TEST_STATE");
    writeModGvarFixture(targetRoot, "TEST_STATE");

    resource::GameResources source;
    resource::GameResources target;
    source.files().addDataPath(sourceRoot);
    target.files().addDataPath(targetRoot);
    const auto sourceGvar = source.fissionGvarByName("sonora", "TEST_STATE");
    REQUIRE(sourceGvar.has_value());

    fission::FissionScriptDependencyAnalysis analysis;
    analysis.sourceReadable = true;
    analysis.complete = true;
    analysis.preprocessingSucceeded = true;
    fission::FissionScriptDependencyReference gvar;
    gvar.symbol = "GVAR_TEST_STATE";
    gvar.kind = fission::FissionScriptDependencyKind::GlobalVariable;
    gvar.numericValue = sourceGvar->index;
    analysis.dependencies.push_back(gvar);

    const auto result = fission::FissionScriptDependencyCompatibilityAnalyzer::analyze(
        analysis, source, target, "sonora");
    REQUIRE(result.dependencies.size() == 1);
    CHECK(result.dependencies.front().status == fission::FissionScriptTargetStatus::Compatible);
    CHECK(result.dependencies.front().targetValue == sourceGvar->index);
}

TEST_CASE("FISSION script target compatibility proposes mod GVARs from source header symbols without a source vault13 table",
    "[qt][project][fission][scripts][dependency][compatibility]")
{
    QTemporaryDir temporary;
    REQUIRE(temporary.isValid());
    const std::filesystem::path root = temporary.path().toStdString();
    const auto sourceRoot = root / "source";
    const auto targetRoot = root / "target";
    std::filesystem::create_directories(sourceRoot / "proto/items");
    std::filesystem::create_directories(targetRoot);
    {
        std::ofstream list(sourceRoot / "proto/items/items.lst", std::ios::binary);
        REQUIRE(list.is_open());
        list << "item001.pro\n";
        REQUIRE(list.good());
        std::ofstream proto(sourceRoot / "proto/items/item001.pro", std::ios::binary);
        REQUIRE(proto.is_open());
        proto << "source-prototype-data";
        REQUIRE(proto.good());
    }
    writeDependencyCompatibilityFixture(targetRoot, "target-prototype-data");

    resource::GameResources source;
    resource::GameResources target;
    source.files().addDataPath(sourceRoot);
    target.files().addDataPath(targetRoot);

    fission::FissionScriptDependencyAnalysis analysis;
    analysis.sourceReadable = true;
    analysis.complete = true;
    analysis.preprocessingSucceeded = true;
    fission::FissionScriptDependencyReference gvar;
    gvar.symbol = "GVAR_HOLODISK_01";
    gvar.kind = fission::FissionScriptDependencyKind::GlobalVariable;
    gvar.numericValue = 101;
    analysis.dependencies.push_back(gvar);

    const auto result = fission::FissionScriptDependencyCompatibilityAnalyzer::analyze(
        analysis, source, target, "targetmod");
    REQUIRE(result.dependencies.size() == 1);
    CHECK(result.dependencies.front().status == fission::FissionScriptTargetStatus::Remappable);
    CHECK(result.dependencies.front().targetValue == static_cast<std::int64_t>(
        fission::makeGvarIndex("targetmod", "HOLODISK_01")));
    CHECK(result.dependencies.front().detail.find("initial value is unavailable") != std::string::npos);
}

TEST_CASE("FISSION script target compatibility does not propose GVARs without a target vanilla registry",
    "[qt][project][fission][scripts][dependency][compatibility]")
{
    QTemporaryDir temporary;
    REQUIRE(temporary.isValid());
    const std::filesystem::path root = temporary.path().toStdString();
    const auto sourceRoot = root / "source";
    const auto targetRoot = root / "target";
    std::filesystem::create_directories(sourceRoot);
    std::filesystem::create_directories(targetRoot);

    resource::GameResources source;
    resource::GameResources target;
    source.files().addDataPath(sourceRoot);
    target.files().addDataPath(targetRoot);

    fission::FissionScriptDependencyAnalysis analysis;
    analysis.sourceReadable = true;
    analysis.complete = true;
    analysis.preprocessingSucceeded = true;
    fission::FissionScriptDependencyReference gvar;
    gvar.symbol = "GVAR_HOLODISK_01";
    gvar.kind = fission::FissionScriptDependencyKind::GlobalVariable;
    gvar.numericValue = 101;
    analysis.dependencies.push_back(gvar);

    const auto result = fission::FissionScriptDependencyCompatibilityAnalyzer::analyze(
        analysis, source, target, "targetmod");
    REQUIRE(result.dependencies.size() == 1);
    CHECK(result.dependencies.front().status == fission::FissionScriptTargetStatus::Unverified);
    CHECK_FALSE(result.dependencies.front().targetValue.has_value());
    CHECK(result.dependencies.front().detail.find("target FISSION GVAR registry") != std::string::npos);
}

TEST_CASE("FISSION script target compatibility compares combat-AI packet identity and settings",
    "[qt][project][fission][scripts][dependency][compatibility]")
{
    QTemporaryDir temporary;
    REQUIRE(temporary.isValid());
    const std::filesystem::path root = temporary.path().toStdString();
    const auto sourceRoot = root / "source";
    const auto targetRoot = root / "target";
    std::filesystem::create_directories(sourceRoot);
    std::filesystem::create_directories(targetRoot);
    writeModAiFixture(sourceRoot, 40);
    writeModAiFixture(targetRoot, 60);

    resource::GameResources source;
    resource::GameResources target;
    source.files().addDataPath(sourceRoot);
    target.files().addDataPath(targetRoot);
    const auto sourcePackets = source.fissionAiPackets();
    REQUIRE(sourcePackets.size() == 1);

    fission::FissionScriptDependencyAnalysis analysis;
    analysis.sourceReadable = true;
    analysis.complete = true;
    analysis.preprocessingSucceeded = true;
    fission::FissionScriptDependencyReference ai;
    ai.symbol = "AI_TEST_PACKET";
    ai.kind = fission::FissionScriptDependencyKind::CombatAi;
    ai.numericValue = sourcePackets.front().packet.packetNum;
    analysis.dependencies.push_back(ai);

    const auto result = fission::FissionScriptDependencyCompatibilityAnalyzer::analyze(
        analysis, source, target, "targetmod");
    REQUIRE(result.dependencies.size() == 1);
    CHECK(result.dependencies.front().status == fission::FissionScriptTargetStatus::Different);
}

TEST_CASE("FISSION script target compatibility is not evaluated for an incomplete source scan",
    "[qt][project][fission][scripts][dependency][compatibility]")
{
    fission::FissionScriptDependencyAnalysis analysis;
    analysis.sourceReadable = true;
    analysis.preprocessingSucceeded = true;
    analysis.complete = false;

    resource::GameResources source;
    resource::GameResources target;
    const auto result = fission::FissionScriptDependencyCompatibilityAnalyzer::analyze(
        analysis, source, target, "targetmod");
    CHECK_FALSE(result.evaluated);
    CHECK(result.dependencies.empty());
}
