#pragma once

#include <QString>
#include <memory>
#include <optional>
#include <string>

QT_BEGIN_NAMESPACE
class QWidget;
QT_END_NAMESPACE

namespace geck {

namespace project {
    class Project;
}

namespace resource {
    class GameResources;
}

class ExternalEditorLauncher;
class Settings;

/// @brief Service connecting runtime script program indices to their editable SSL source.
///
/// Resolves FISSION program indices through the active target/dependency/project registry.
/// In an active FISSION project, Edit Source opens MUCK's integrated SSL editor and saves a
/// project-owned copy. Existing sources from configured source roots or mounted resources seed
/// the editor when the project does not yet have its own copy. Non-project workflows retain the
/// configured external-editor path.

class ScriptSourceService {
public:
    ScriptSourceService(resource::GameResources& resources, std::shared_ptr<Settings> settings,
        ExternalEditorLauncher& editorLauncher, QWidget* dialogParent);

    /// Rebind after MainWindow replaces its active GameResources instance.
    void setResources(resource::GameResources& resources) noexcept { _resources = &resources; }
    void setProject(const project::Project* project) noexcept { _project = project; }

    /// Open the .ssl source behind a runtime `programIndex` in the appropriate editor.
    void editScriptSource(int programIndex);

private:
    /// The active script catalogue entry at `programIndex` reduced to its bare program name,
    /// or an empty string (with an error dialog shown) when it cannot be resolved.
    std::string resolveBaseName(int programIndex);

    /// Read an existing source to seed a new project-owned copy.
    std::optional<std::string> readInitialSourceContents(const std::string& baseName) const;

    resource::GameResources* _resources;
    const project::Project* _project = nullptr;
    std::shared_ptr<Settings> _settings;
    ExternalEditorLauncher& _editorLauncher;
    QWidget* _dialogParent;
};

} // namespace geck
