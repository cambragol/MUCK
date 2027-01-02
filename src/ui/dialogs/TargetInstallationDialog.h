#pragma once

#include <QDialog>

#include <optional>
#include <filesystem>
#include <vector>

#include "project/TargetInstallation.h"

QT_BEGIN_NAMESPACE
class QLabel;
class QLineEdit;
class QPushButton;
class QCheckBox;
QT_END_NAMESPACE

namespace geck {

/// Selects and structurally verifies the local installation for a project's fixed target profile.
/// MUCK verifies that the installation is readable; the user explicitly confirms its game identity
/// when MUCK cannot prove it from reliable content signatures.
class TargetInstallationDialog final : public QDialog {
    Q_OBJECT

public:
    explicit TargetInstallationDialog(
        project::TargetProfileId target,
        std::optional<project::TargetInstallation> current = std::nullopt,
        QWidget* parent = nullptr);

    [[nodiscard]] std::optional<project::TargetInstallation> takeInstallation();

private:
    void browse();
    void autoDetect();
    void verify();
    void updateAcceptState();
    void acceptSelection();

    const project::TargetProfile* _target = nullptr;
    QLineEdit* _pathEdit = nullptr;
    QLabel* _statusLabel = nullptr;
    QCheckBox* _identityCheck = nullptr;
    QPushButton* _verifyButton = nullptr;
    QPushButton* _acceptButton = nullptr;
    std::optional<project::TargetInstallation> _current;
    std::optional<project::TargetInstallation> _selection;
    std::optional<std::filesystem::path> _verifiedRoot;
    std::vector<std::filesystem::path> _verifiedDataPaths;
};

} // namespace geck
