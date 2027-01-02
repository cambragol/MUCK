#pragma once

#include <QDialog>
#include <QString>

#include <optional>
#include <filesystem>
#include <memory>
#include <string_view>
#include <tuple>
#include <vector>

#include "fission/FissionArtRegistry.h"
#include "project/FissionGameContentProject.h"
#include "project/Project.h"

class QComboBox;
class QPushButton;
class QTableWidget;
class QTabWidget;

namespace geck { class Settings; }

namespace geck {
namespace resource {
class GameResources;
class ExternalResourceSourceManager;
}

/// FISSION project authoring for GVARs, Pip-Boy quests, holodisks, and NPC
/// presentation. These managers share one symbolic model and transactional store.
class FissionGameContentProjectDialog final : public QDialog {
public:
    enum class Page {
        Gvars,
        Quests,
        Holodisks,
        NpcPresentation,
    };

    FissionGameContentProjectDialog(
        const project::Project& project,
        const project::FissionGameContentProject& content,
        resource::GameResources& resources,
        Page initialPage,
        QWidget* parent = nullptr);

    [[nodiscard]] bool changed() const noexcept { return _changed; }

    /// Supply the same active-project services used by the Virtual File Browser. Required
    /// for the source-aware FRM pickers on the NPC Presentation page.
    void setResourceBrowserContext(
        std::shared_ptr<Settings> settings,
        std::shared_ptr<resource::GameResources> activeResources,
        resource::ExternalResourceSourceManager* externalSources,
        std::vector<std::filesystem::path> baseGameDataPaths);

private:
    struct GvarOption {
        project::FissionGvarReference reference;
        int runtimeIndex = -1;
        QString label;
    };

    void refreshGvarOptions();
    void refreshGvarTable();
    void refreshQuestTable();
    void refreshHolodiskTable();
    void refreshHeadTable();
    void refreshBackgroundTable();
    void addGvar();
    void editGvar();
    void removeGvar();
    void showGvarReferences();
    void addQuest();
    void editQuest();
    void removeQuest();
    void addHolodisk();
    void editHolodisk();
    void removeHolodisk();
    void addHead();
    void editHead();
    void removeHead();
    void importHeadArt();
    void importHeadArtFromDisk();
    void importHeadVoiceFolder();
    void addBackground();
    void removeBackground();
    void importBackgroundArt();
    void importBackgroundArtFromDisk();
    [[nodiscard]] std::optional<std::string> selectExistingArtName(std::string_view category);
    [[nodiscard]] std::optional<std::string> importMountedArt(std::string_view category);
    void saveProject();
    [[nodiscard]] project::FissionGameContentResolveContext makeResolver() const;
    [[nodiscard]] std::optional<int> resolveGvar(const project::FissionGvarReference& reference) const;
    [[nodiscard]] std::optional<int> resolveArea(std::string_view areaName) const;
    [[nodiscard]] QString gvarReferenceLabel(const project::FissionGvarReference& reference) const;
    [[nodiscard]] int selectedGvarIndex() const;
    [[nodiscard]] int selectedQuestIndex() const;
    [[nodiscard]] int selectedHolodiskIndex() const;
    [[nodiscard]] int selectedHeadIndex() const;
    [[nodiscard]] int selectedBackgroundIndex() const;
    [[nodiscard]] std::optional<int> resolveBackgroundIndex(std::string_view assetName) const;
    [[nodiscard]] bool artAssetAvailable(fission::ArtType type, std::string_view assetName) const;

    const project::Project& _project;
    resource::GameResources& _resources;
    std::shared_ptr<resource::GameResources> _resourcesShared;
    std::shared_ptr<Settings> _settings;
    resource::ExternalResourceSourceManager* _externalResourceSources = nullptr;
    std::vector<std::filesystem::path> _baseGameDataPaths;
    project::FissionGameContentProject _workingCopy;
    std::vector<GvarOption> _gvarOptions;
    QTabWidget* _tabs = nullptr;
    QTableWidget* _gvarTable = nullptr;
    QTableWidget* _questTable = nullptr;
    QTableWidget* _holodiskTable = nullptr;
    QTableWidget* _headTable = nullptr;
    QTableWidget* _backgroundTable = nullptr;
    QPushButton* _editGvarButton = nullptr;
    QPushButton* _removeGvarButton = nullptr;
    QPushButton* _findGvarReferencesButton = nullptr;
    QPushButton* _editQuestButton = nullptr;
    QPushButton* _removeQuestButton = nullptr;
    QPushButton* _editHolodiskButton = nullptr;
    QPushButton* _removeHolodiskButton = nullptr;
    QPushButton* _editHeadButton = nullptr;
    QPushButton* _removeHeadButton = nullptr;
    QPushButton* _importHeadVoiceButton = nullptr;
    QPushButton* _removeBackgroundButton = nullptr;
    bool _changed = false;
};

} // namespace geck
