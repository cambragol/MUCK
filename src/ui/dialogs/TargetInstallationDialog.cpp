#include "TargetInstallationDialog.h"

#include "project/ProjectTarget.h"
#include "resource/TargetInstallationValidator.h"
#include "ui/Settings.h"
#include "util/Utf8Path.h"

#include <QCheckBox>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QVBoxLayout>
#include <QDir>
#include <QMessageBox>
#include <QPalette>

#include <algorithm>
#include <array>
#include <filesystem>
#include <string_view>

namespace geck {
namespace {

std::filesystem::path pathFromQString(const QString& value)
{
    const QByteArray utf8 = value.toUtf8();
    return util::pathFromUtf8(std::string_view(utf8.constData(), static_cast<std::size_t>(utf8.size())));
}

QString pathToQString(const std::filesystem::path& path)
{
    const std::u8string utf8 = path.u8string();
    return QString::fromUtf8(reinterpret_cast<const char*>(utf8.data()), static_cast<qsizetype>(utf8.size()));
}

std::vector<std::filesystem::path> candidateInstallations(project::TargetGameId game)
{
    std::vector<std::filesystem::path> candidates;
    const auto append = [&candidates](const std::filesystem::path& path) {
        if (!path.empty() && std::find(candidates.begin(), candidates.end(), path) == candidates.end()) {
            candidates.push_back(path);
        }
    };

    if (game == project::TargetGameId::Fallout2) {
        for (const auto& installation : Settings::detectFallout2InstallationsDetailed()) {
            append(installation.path);
        }
    }

    std::vector<std::string> names;
    switch (game) {
        case project::TargetGameId::Fallout1:
            names = { "Fallout 1", "Fallout", "fallout1" };
            break;
        case project::TargetGameId::Fallout2:
            names = { "Fallout 2", "Fallout2" };
            break;
        case project::TargetGameId::FalloutSonora:
            names = { "Fallout Sonora", "Fallout_Sonora", "Fallout-Sonora", "Sonora" };
            break;
        case project::TargetGameId::FalloutNevada:
            names = { "Fallout Nevada", "Fallout_Nevada", "Fallout-Nevada", "Nevada" };
            break;
    }

#ifdef __APPLE__
    const std::array<std::filesystem::path, 2> roots{{
        "/Applications",
        std::filesystem::path(QDir::homePath().toStdString()) / "Applications",
    }};
#elif defined(_WIN32)
    const std::array<std::filesystem::path, 3> roots{{
        "C:/Program Files",
        "C:/Program Files (x86)",
        "D:/Games",
    }};
#else
    const std::array<std::filesystem::path, 3> roots{{
        "/opt",
        "/usr/local/games",
        std::filesystem::path(QDir::homePath().toStdString()) / ".local/share/Steam/steamapps/common",
    }};
#endif
    for (const auto& root : roots) {
        for (const std::string& name : names) {
            append(root / name);
            append(root / (name + ".app"));
        }
    }
    return candidates;
}

} // namespace

TargetInstallationDialog::TargetInstallationDialog(
    project::TargetProfileId target,
    std::optional<project::TargetInstallation> current,
    QWidget* parent)
    : QDialog(parent)
    , _target(project::findTargetProfile(target))
    , _current(std::move(current))
{
    setWindowTitle(tr("Project Target Installation"));
    setModal(true);

    auto* layout = new QVBoxLayout(this);
    auto* intro = new QLabel(this);
    const project::TargetGame* baseGame = _target != nullptr
        ? project::findTargetGame(_target->baseGame) : nullptr;
    if (_target != nullptr && baseGame != nullptr) {
        intro->setText(tr("Choose the installation that supplies the base resources for %1. "
                          "MUCK checks that the base archives or extracted resource folders and required resource lists are readable, "
                          "but file structure alone cannot reliably identify every total conversion. "
                          "Confirm that this installation is %2.")
            .arg(QString::fromUtf8(_target->displayName.data(), static_cast<qsizetype>(_target->displayName.size())),
                 QString::fromUtf8(baseGame->displayName.data(), static_cast<qsizetype>(baseGame->displayName.size()))));
    } else {
        intro->setText(tr("The selected project target is unsupported."));
    }
    intro->setWordWrap(true);
    layout->addWidget(intro);

    auto* form = new QFormLayout();
    auto* pathRow = new QHBoxLayout();
    _pathEdit = new QLineEdit(this);
    _pathEdit->setObjectName(QStringLiteral("targetInstallationPathEdit"));
    _pathEdit->setPlaceholderText(tr("Game folder containing master.dat and critter.dat, or extracted master/critter folders"));
    pathRow->addWidget(_pathEdit, 1);
    auto* browseButton = new QPushButton(tr("Browse..."), this);
    connect(browseButton, &QPushButton::clicked, this, &TargetInstallationDialog::browse);
    pathRow->addWidget(browseButton);
    form->addRow(tr("Installation folder:"), pathRow);
    layout->addLayout(form);

    auto* actions = new QHBoxLayout();
    auto* autoButton = new QPushButton(tr("Auto-Detect"), this);
    connect(autoButton, &QPushButton::clicked, this, &TargetInstallationDialog::autoDetect);
    actions->addWidget(autoButton);
    _verifyButton = new QPushButton(tr("Verify Installation"), this);
    _verifyButton->setObjectName(QStringLiteral("verifyTargetInstallationButton"));
    connect(_verifyButton, &QPushButton::clicked, this, &TargetInstallationDialog::verify);
    actions->addWidget(_verifyButton);
    actions->addStretch();
    layout->addLayout(actions);

    _statusLabel = new QLabel(this);
    _statusLabel->setObjectName(QStringLiteral("targetInstallationStatus"));
    _statusLabel->setWordWrap(true);
    layout->addWidget(_statusLabel);

    _identityCheck = new QCheckBox(this);
    _identityCheck->setObjectName(QStringLiteral("confirmTargetGameIdentity"));
    if (baseGame != nullptr) {
        _identityCheck->setText(tr("I confirm this installation is %1")
            .arg(QString::fromUtf8(baseGame->displayName.data(), static_cast<qsizetype>(baseGame->displayName.size()))));
    }
    _identityCheck->setEnabled(false);
    connect(_identityCheck, &QCheckBox::toggled, this, &TargetInstallationDialog::updateAcceptState);
    connect(_pathEdit, &QLineEdit::textEdited, this, [this] {
        _verifiedRoot.reset();
        _verifiedDataPaths.clear();
        _identityCheck->setEnabled(false);
        _identityCheck->setChecked(false);
        _statusLabel->setText(tr("Path changed. Verify the installation again."));
        updateAcceptState();
    });
    layout->addWidget(_identityCheck);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Cancel, this);
    _acceptButton = buttons->addButton(tr("Use Installation"), QDialogButtonBox::AcceptRole);
    _acceptButton->setObjectName(QStringLiteral("useTargetInstallationButton"));
    _acceptButton->setEnabled(false);
    _acceptButton->setDefault(true);
    connect(_acceptButton, &QPushButton::clicked, this, &TargetInstallationDialog::acceptSelection);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttons);

    if (_current) {
        _pathEdit->setText(pathToQString(_current->rootPath));
        // Existing explicit user confirmation remains valid for the same project's target.
        _identityCheck->setChecked(_current->identitySource == project::TargetInstallationIdentitySource::UserConfirmed
            && _target != nullptr && _current->game == _target->baseGame);
        verify();
    }
    resize(680, sizeHint().height());
}

std::optional<project::TargetInstallation> TargetInstallationDialog::takeInstallation()
{
    return std::move(_selection);
}

void TargetInstallationDialog::browse()
{
    const QString current = _pathEdit->text().trimmed();
    const QString start = current.isEmpty() ? QDir::homePath() : current;
    const QString selected = QFileDialog::getExistingDirectory(this, tr("Choose Base Game Installation"), start);
    if (selected.isEmpty()) {
        return;
    }
    _pathEdit->setText(QDir::toNativeSeparators(selected));
    _verifiedRoot.reset();
    _verifiedDataPaths.clear();
    _identityCheck->setChecked(false);
    _identityCheck->setEnabled(false);
    _statusLabel->setText(tr("Folder selected. Verify it before continuing."));
    _statusLabel->setStyleSheet(QString());
    updateAcceptState();
}

void TargetInstallationDialog::autoDetect()
{
    if (_target == nullptr) {
        return;
    }
    const auto candidates = candidateInstallations(_target->baseGame);
    for (const auto& candidate : candidates) {
        const auto report = resource::validateTargetInstallation(candidate, *_target);
        if (!report.valid) {
            continue;
        }
        _pathEdit->setText(pathToQString(report.rootPath));
        _verifiedRoot = report.rootPath;
        _verifiedDataPaths = report.dataPaths;
        _identityCheck->setEnabled(true);
        _identityCheck->setChecked(false);
        _statusLabel->setText(tr("A structurally valid candidate was found. Confirm that this installation is the selected target game."));
        _statusLabel->setStyleSheet(QStringLiteral("color: %1;").arg(palette().color(QPalette::Link).name()));
        updateAcceptState();
        return;
    }

    _verifiedRoot.reset();
    _verifiedDataPaths.clear();
    _identityCheck->setChecked(false);
    _identityCheck->setEnabled(false);
    _statusLabel->setText(tr("No matching installation candidate was found automatically. Browse to the installation folder instead."));
    _statusLabel->setStyleSheet(QString());
    updateAcceptState();
}

void TargetInstallationDialog::verify()
{
    if (_target == nullptr) {
        _statusLabel->setText(tr("The selected target profile is not supported."));
        return;
    }
    const std::filesystem::path selected = pathFromQString(_pathEdit->text().trimmed());
    const auto report = resource::validateTargetInstallation(selected, *_target);
    if (!report.valid) {
        _verifiedRoot.reset();
        _verifiedDataPaths.clear();
        _identityCheck->setChecked(false);
        _identityCheck->setEnabled(false);
        _statusLabel->setText(QString::fromStdString(report.error));
        _statusLabel->setStyleSheet(QStringLiteral("color: %1;").arg(palette().color(QPalette::BrightText).name()));
        updateAcceptState();
        return;
    }

    _verifiedRoot = report.rootPath;
    _verifiedDataPaths = report.dataPaths;
    _pathEdit->setText(pathToQString(report.rootPath));
    _identityCheck->setEnabled(true);
    _statusLabel->setText(tr("Installation structure verified. The master and critter layers, required art lists and color.pal are readable. "
                             "This verifies the resource layout, not the game's identity."));
    _statusLabel->setStyleSheet(QStringLiteral("color: %1;").arg(palette().color(QPalette::Link).name()));
    updateAcceptState();
}

void TargetInstallationDialog::updateAcceptState()
{
    const bool pathMatches = _verifiedRoot.has_value()
        && pathFromQString(_pathEdit->text().trimmed()).lexically_normal() == _verifiedRoot->lexically_normal();
    if (_acceptButton != nullptr) {
        _acceptButton->setEnabled(pathMatches && _identityCheck->isEnabled() && _identityCheck->isChecked());
    }
}

void TargetInstallationDialog::acceptSelection()
{
    if (_target == nullptr || !_verifiedRoot || !_identityCheck->isChecked()) {
        return;
    }
    project::TargetInstallation installation;
    installation.game = _target->baseGame;
    installation.rootPath = *_verifiedRoot;
    installation.identitySource = project::TargetInstallationIdentitySource::UserConfirmed;
    _selection = std::move(installation);
    accept();
}

} // namespace geck
