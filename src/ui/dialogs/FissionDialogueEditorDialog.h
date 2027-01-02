#pragma once

#include "project/FissionDialogueProject.h"
#include "project/FissionGameContentProject.h"
#include "project/Project.h"

#include <QDialog>
#include <QString>

#include <optional>
#include <string>
#include <vector>

class QLabel;
class QComboBox;
class QLineEdit;
class QListWidget;
class QPushButton;

namespace geck {
class DialogueScreenWidget;
namespace resource {
class GameResources;
}

/// Visual editor for the project-owned, native FISSION dialogue graph.
/// Runtime output is generated separately; the registered script source is never rewritten.
class FissionDialogueEditorDialog final : public QDialog {
    Q_OBJECT

public:
    FissionDialogueEditorDialog(
        const project::Project& project,
        std::string scriptName,
        int scriptProgramIndex,
        QString critterName,
        resource::GameResources* resources = nullptr,
        QWidget* parent = nullptr);

    [[nodiscard]] bool isReady() const noexcept { return _ready; }
    [[nodiscard]] const project::FissionDialogueProject& dialogue() const noexcept { return _dialogue; }

private slots:
    void selectNode(int row);
    void addNode();
    void removeNode();
    void makeStartNode();
    void addOption();
    void editOption();
    void removeOption();
    void followPreviewOption(int index);
    void save();
    void copyIntegrationSnippet();

private:
    void buildUi();
    void loadPreviewAssets(const project::FissionHeadDefinition* head);
    void refreshPreviewAssets();
    void refreshNodes();
    void refreshOptions();
    void refreshPreview();
    void loadCurrentNode();
    void storeCurrentNode();
    void setStatus(const QString& text, bool error = false);
    [[nodiscard]] int currentNodeIndex() const;
    [[nodiscard]] int nextMessageId() const;
    [[nodiscard]] QString integrationSnippet() const;

    const project::Project& _project;
    resource::GameResources* _resources = nullptr;
    std::string _scriptName;
    int _scriptProgramIndex = -1;
    QString _critterName;
    project::FissionDialogueProject _dialogue;
    std::optional<project::FissionHeadDefinition> _previewHead;
    bool _ready = false;
    bool _loadingUi = false;
    bool _metadataExisted = false;

    DialogueScreenWidget* _screen = nullptr;
    QComboBox* _previewReaction = nullptr;
    QListWidget* _nodeList = nullptr;
    QLineEdit* _replyEdit = nullptr;
    QLineEdit* _voiceEdit = nullptr;
    QListWidget* _optionList = nullptr;
    QLabel* _headInfo = nullptr;
    QLabel* _previewHint = nullptr;
    QLabel* _status = nullptr;
    QPushButton* _removeNodeButton = nullptr;
    QPushButton* _makeStartButton = nullptr;
    QPushButton* _removeOptionButton = nullptr;
};

} // namespace geck
