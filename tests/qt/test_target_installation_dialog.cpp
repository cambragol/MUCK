#include <catch2/catch_test_macros.hpp>

#include "ui/dialogs/NewProjectDialog.h"
#include "ui/dialogs/TargetInstallationDialog.h"

#include <QCheckBox>
#include <QLabel>
#include <QPushButton>

TEST_CASE("New Project cannot be created before selecting a verified target installation", "[qt][project][target-installation]")
{
    geck::NewProjectDialog dialog;
    auto* createButton = dialog.findChild<QPushButton*>(QStringLiteral("createProjectButton"));
    auto* installationButton = dialog.findChild<QPushButton*>(QStringLiteral("selectProjectTargetInstallationButton"));
    auto* installationStatus = dialog.findChild<QLabel*>(QStringLiteral("projectTargetInstallationStatus"));

    REQUIRE(createButton != nullptr);
    REQUIRE(installationButton != nullptr);
    REQUIRE(installationStatus != nullptr);
    CHECK_FALSE(createButton->isEnabled());
    CHECK(installationStatus->text().contains("required before the project can be created"));
}

TEST_CASE("Target installation identity must be explicitly confirmed by the user", "[qt][project][target-installation]")
{
    geck::TargetInstallationDialog dialog(geck::project::TargetProfileId::FissionSonora);
    auto* useButton = dialog.findChild<QPushButton*>(QStringLiteral("useTargetInstallationButton"));
    auto* identityCheck = dialog.findChild<QCheckBox*>(QStringLiteral("confirmTargetGameIdentity"));

    REQUIRE(useButton != nullptr);
    REQUIRE(identityCheck != nullptr);
    CHECK_FALSE(useButton->isEnabled());
    CHECK_FALSE(identityCheck->isEnabled());
    CHECK(identityCheck->text().contains("Fallout Sonora"));
}
