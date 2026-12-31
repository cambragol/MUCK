#pragma once

#include <filesystem>
#include <string>

#include <QDialog>
#include <QString>

#include "project/Project.h"

QT_BEGIN_NAMESPACE
class QLabel;
class QPlainTextEdit;
QT_END_NAMESPACE

namespace geck {

/// Edits one project-owned FISSION SSL source file.
/// The file is saved atomically inside the project workspace; this dialog does not compile it.
class FissionScriptSourceEditorDialog final : public QDialog {
    Q_OBJECT

public:
    FissionScriptSourceEditorDialog(
        const project::Project& project,
        std::string scriptName,
        QWidget* parent = nullptr);

    [[nodiscard]] const std::filesystem::path& sourcePath() const noexcept { return _sourcePath; }

public slots:
    void reject() override;

private slots:
    void saveSource();
    void compileSource();
    void updateModifiedState();

private:
    [[nodiscard]] bool loadSource();
    [[nodiscard]] bool saveSourceFile(QString* errorMessage = nullptr);
    [[nodiscard]] bool isSafeSourcePath(std::string* error = nullptr) const;

    const project::Project& _project;
    std::string _scriptName;
    std::filesystem::path _sourcePath;
    QPlainTextEdit* _editor = nullptr;
    QLabel* _statusLabel = nullptr;
    bool _loadSucceeded = false;
};

} // namespace geck
