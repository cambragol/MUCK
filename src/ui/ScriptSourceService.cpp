#include "ScriptSourceService.h"

#include "ExternalEditorLauncher.h"
#include "dialogs/FissionScriptSourceEditorDialog.h"
#include "project/Project.h"
#include "project/FissionScriptProject.h"
#include "QtDialogs.h"
#include "Settings.h"
#include "format/lst/Lst.h"
#include "reader/ReaderExceptions.h"
#include "resource/GameResources.h"
#include "resource/ResourcePaths.h"
#include "resource/ScriptSourceLocator.h"
#include "resource/WritableDataRoot.h"

#include <spdlog/spdlog.h>

#include <filesystem>
#include <fstream>
#include <iterator>

namespace geck {

namespace fs = std::filesystem;

ScriptSourceService::ScriptSourceService(resource::GameResources& resources,
    std::shared_ptr<Settings> settings, ExternalEditorLauncher& editorLauncher, QWidget* dialogParent)
    : _resources(&resources)
    , _settings(std::move(settings))
    , _editorLauncher(editorLauncher)
    , _dialogParent(dialogParent) {
}

std::string ScriptSourceService::resolveBaseName(int programIndex) {
    // FISSION program indices can be hashed mod indices, so resolve against the active
    // target/dependency/project registry before attempting the classic scripts.lst fallback.
    if (_resources != nullptr) {
        if (const auto script = _resources->fissionScript(programIndex)) {
            if (!script->name.empty()) {
                return script->name;
            }
        }
    }

    // Retain the classic lookup for non-FISSION data sets whose script registry is unavailable.
    try {
        const Lst* lst = _resources != nullptr
            ? _resources->repository().load<Lst>(std::string(ResourcePaths::Lst::SCRIPTS))
            : nullptr;
        if (lst != nullptr && programIndex >= 0
            && static_cast<size_t>(programIndex) < lst->list().size()) {
            const std::string baseName
                = resource::scriptBaseName(lst->list().at(static_cast<size_t>(programIndex)));
            if (!baseName.empty()) {
                return baseName;
            }
        }
    } catch (const FileReaderException& e) {
        spdlog::warn("scripts.lst not available: {}", e.what());
    }

    QtDialogs::showError(_dialogParent, "Edit Script",
        QString("Script program index %1 was not found in the active script catalogue (target, dependencies, and project). "
                "Check that the relevant resources are mounted and the script is registered.")
            .arg(programIndex));
    return {};
}

std::optional<std::string> ScriptSourceService::readInitialSourceContents(const std::string& baseName) const {
    if (_settings) {
        const auto sourcePaths = _settings->getScriptSourcePaths();
        if (const auto match = resource::findScriptSourceInRoots(sourcePaths, baseName)) {
            std::ifstream input(match->file, std::ios::binary);
            if (input) {
                return std::string(std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>());
            }
        }
    }

    if (_resources != nullptr) {
        const auto source = resource::locateScriptSource(_resources->files(), baseName);
        if (source) {
            if (const auto bytes = _resources->files().readRawBytes(source->vfsPath)) {
                if (bytes->empty()) {
                    return std::string{};
                }
                return std::string(reinterpret_cast<const char*>(bytes->data()), bytes->size());
            }
        }
    }
    return std::nullopt;
}

void ScriptSourceService::editScriptSource(int programIndex) {
    const std::string baseName = resolveBaseName(programIndex);
    if (baseName.empty()) {
        return;
    }

    // FISSION projects own their editable script overrides. Open those in MUCK's editor,
    // seeding a new project copy from an existing target/dependency/source-root SSL when found.
    if (_project != nullptr && _project->isFissionMod()) {
        std::optional<std::string> initialSource;
        bool projectSourceExists = false;
        if (const auto relative = project::fissionScriptSourceRelativePath(baseName)) {
            const auto path = _project->workspace().resolveContentPath(*relative);
            std::error_code ec;
            projectSourceExists = path && _project->workspace().isSafeContentPath(*path)
                && std::filesystem::is_regular_file(*path, ec) && !ec;
        }
        if (!projectSourceExists) {
            initialSource = readInitialSourceContents(baseName);
        }

        // Do not offer a blank source editor for an existing compiled program. FISSION's
        // runtime .int files cannot be decompiled, and saving an empty replacement would
        // silently destroy behavior. A new, not-yet-compiled project script may start blank.
        const auto registeredScript = _resources != nullptr
            ? _resources->fissionScript(programIndex) : std::nullopt;
        if (!projectSourceExists && !initialSource && registeredScript && registeredScript->programAvailable) {
            QtDialogs::showError(_dialogParent, "Edit FISSION Script",
                QString("No SSL source is available for '%1'. MUCK will not replace its existing compiled "
                        "program with an empty source file. Add the script's source tree or import its source "
                        "into the project first.")
                    .arg(QString::fromStdString(baseName)));
            return;
        }

        FissionScriptSourceEditorDialog dialog(
            *_project, baseName, _dialogParent, std::move(initialSource));
        QObject::connect(&dialog, &FissionScriptSourceEditorDialog::compiledOutputChanged,
            _dialogParent, [this]() {
                if (_resources != nullptr) {
                    _resources->files().refresh();
                    (void)_resources->rebuildFissionScriptRegistry();
                }
            });
        if (dialog.exec() == QDialog::Accepted && _resources != nullptr) {
            _resources->files().refresh();
        }
        return;
    }

    // Non-project workflows continue to use the configured external editor.
    if (_settings) {
        const auto sourcePaths = _settings->getScriptSourcePaths();
        bool ambiguous = false;
        const auto match = resource::findScriptSourceInRoots(sourcePaths, baseName, &ambiguous);
        if (match) {
            if (ambiguous) {
                spdlog::warn("Edit Script: multiple sources named '{}.ssl' under the script-source roots; opening {}",
                    baseName, match->file.string());
            }
            _editorLauncher.openFileInWorkspace(QString::fromStdString(match->file.string()),
                QString::fromStdString(match->sourceRoot.string()));
            return;
        }
    }

    if (_resources == nullptr) {
        QtDialogs::showError(_dialogParent, "Edit Script", "No active game resources are available.");
        return;
    }
    auto& files = _resources->files();

    // 1) A loose .ssl in the mounted data: open it directly.
    if (const auto source = resource::locateScriptSource(files, baseName)) {
        if (!source->insideDat && !source->diskPath.empty()) {
            // A native path — openFile() would try to resolve it as a VFS path and fail, so open it
            // directly (no workspace: this loose file isn't part of a marked source tree).
            _editorLauncher.openFileInWorkspace(QString::fromStdString(source->diskPath.string()), QString());
            return;
        }

        // 2) The .ssl exists but only inside a DAT: extract an editable copy that shadows it.
        const auto writableRoot = _settings->resolveWritableDataPath();
        if (!writableRoot) {
            QtDialogs::showError(_dialogParent, "Edit Script",
                "The source lives inside a DAT archive, but no writable data folder is "
                "configured to extract it to. Add a folder in Preferences › Data Paths.");
            return;
        }
        if (!QtDialogs::showQuestion(_dialogParent, "Edit Script",
                QString("The source for \"%1\" is inside a DAT archive.\n\nExtract an editable "
                        "copy to %2?")
                    .arg(QString::fromStdString(baseName),
                        QString::fromStdString((*writableRoot / source->vfsPath).string())))) {
            return;
        }
        try {
            const fs::path copy
                = resource::ensureWritableCopy(files, *writableRoot, source->vfsPath.generic_string());
            files.refresh(); // the loose copy must shadow the DAT on the next lookup
            _editorLauncher.openFileInWorkspace(QString::fromStdString(copy.string()), QString());
        } catch (const resource::WritableCopyError& e) {
            QtDialogs::showError(_dialogParent, "Edit Script",
                QString("Extracting the source failed: %1").arg(e.what()));
        }
        return;
    }

    // 3) No .ssl source anywhere. Gecko does not decompile — the source has to come from a source
    //    tree. Point the user at "Mark as Script Source" (e.g. the Restoration Project's scripts_src).
    QtDialogs::showError(_dialogParent, "Edit Script",
        QString("No SSL source (scripts/%1.ssl) was found for \"%1\" in the mounted data.\n\n"
                "Add the script sources — e.g. the Restoration Project's scripts_src — as a data "
                "path and mark it with \"Mark as Script Source\" in Preferences › Data Paths.")
            .arg(QString::fromStdString(baseName)));
}

} // namespace geck
