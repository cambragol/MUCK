#pragma once

#include <QDialog>
#include <QString>

#include <optional>
#include <string_view>
#include <tuple>
#include <vector>

#include "project/FissionGameContentProject.h"
#include "project/Project.h"

class QComboBox;
class QPushButton;
class QTableWidget;
class QTabWidget;

namespace geck {
namespace resource {
class GameResources;
}

/// FISSION project authoring for project GVARs and Pip-Boy quests. The two
/// managers share one symbolic model and one transactional project store.
class FissionGameContentProjectDialog final : public QDialog {
public:
    enum class Page {
        Gvars,
        Quests,
    };

    FissionGameContentProjectDialog(
        const project::Project& project,
        const project::FissionGameContentProject& content,
        resource::GameResources& resources,
        Page initialPage,
        QWidget* parent = nullptr);

    [[nodiscard]] bool changed() const noexcept { return _changed; }

private:
    struct GvarOption {
        project::FissionGvarReference reference;
        int runtimeIndex = -1;
        QString label;
    };

    void refreshGvarOptions();
    void refreshGvarTable();
    void refreshQuestTable();
    void addGvar();
    void editGvar();
    void removeGvar();
    void showGvarReferences();
    void addQuest();
    void editQuest();
    void removeQuest();
    void saveProject();
    [[nodiscard]] project::FissionGameContentResolveContext makeResolver() const;
    [[nodiscard]] std::optional<int> resolveGvar(const project::FissionGvarReference& reference) const;
    [[nodiscard]] std::optional<int> resolveArea(std::string_view areaName) const;
    [[nodiscard]] QString gvarReferenceLabel(const project::FissionGvarReference& reference) const;
    [[nodiscard]] int selectedGvarIndex() const;
    [[nodiscard]] int selectedQuestIndex() const;

    const project::Project& _project;
    resource::GameResources& _resources;
    project::FissionGameContentProject _workingCopy;
    std::vector<GvarOption> _gvarOptions;
    QTabWidget* _tabs = nullptr;
    QTableWidget* _gvarTable = nullptr;
    QTableWidget* _questTable = nullptr;
    QPushButton* _editGvarButton = nullptr;
    QPushButton* _removeGvarButton = nullptr;
    QPushButton* _findGvarReferencesButton = nullptr;
    QPushButton* _editQuestButton = nullptr;
    QPushButton* _removeQuestButton = nullptr;
    bool _changed = false;
};

} // namespace geck
