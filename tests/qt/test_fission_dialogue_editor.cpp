#include <catch2/catch_test_macros.hpp>

#include "project/FissionDialogueProjectStore.h"
#include "project/Project.h"
#include "ui/dialogs/FissionDialogueEditorDialog.h"

#include <QApplication>
#include <QClipboard>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QLineEdit>
#include <QPushButton>
#include <QTemporaryDir>
#include <QTimer>
#include <QSpinBox>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

namespace {

geck::project::ProjectDescriptor makeDialogueEditorDescriptor()
{
    geck::project::ProjectDescriptor descriptor;
    descriptor.projectId = "123e4567-e89b-42d3-a456-426614174001";
    descriptor.displayName = "FISSION Dialogue Editor Test";
    descriptor.internalName = "dialogue_editor_test";
    descriptor.target = geck::project::TargetProfileId::FissionFallout2;
    return descriptor;
}

std::string readFile(const std::filesystem::path& path)
{
    std::ifstream input(path, std::ios::binary);
    return { std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>() };
}

} // namespace

TEST_CASE("FISSION Dialogue Studio edits project data and preserves the main SSL source", "[qt][project][fission][dialogue]")
{
    QTemporaryDir temporary;
    REQUIRE(temporary.isValid());
    const std::filesystem::path root = std::filesystem::path(temporary.path().toStdString()) / "DialogueProject";
    auto project = geck::project::Project::create(makeDialogueEditorDescriptor(), root);
    std::string error;
    REQUIRE(project.createWorkspace(&error));

    const auto mainSource = root / "scripts" / "npc_test.ssl";
    std::filesystem::create_directories(mainSource.parent_path());
    {
        std::ofstream output(mainSource, std::ios::binary);
        output << "procedure talk_p_proc begin\n    debug_msg(\"keep this\");\nend\n";
    }
    const std::string originalSource = readFile(mainSource);

    geck::FissionDialogueEditorDialog dialog(project, "npc_test", 1500, QStringLiteral("Test Guard"));
    REQUIRE(dialog.isReady());
    CHECK(dialog.dialogue().scriptName == "npc_test");
    REQUIRE(dialog.dialogue().nodes.size() == 1);
    CHECK(dialog.dialogue().nodes.front().id == "start");

    auto* reply = dialog.findChild<QLineEdit*>(QStringLiteral("fissionDialogueReplyText"));
    REQUIRE(reply != nullptr);
    reply->setText(QStringLiteral("Halt! State your business."));

    auto* addOption = dialog.findChild<QPushButton*>(QStringLiteral("addFissionDialogueOptionButton"));
    REQUIRE(addOption != nullptr);
    bool optionDialogConfigured = false;
    QTimer::singleShot(0, [&optionDialogConfigured] {
        auto* optionDialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if (optionDialog == nullptr) return;
        auto* text = optionDialog->findChild<QLineEdit*>(QStringLiteral("fissionDialogueOptionText"));
        auto* target = optionDialog->findChild<QComboBox*>(QStringLiteral("fissionDialogueOptionTarget"));
        auto* intelligence = optionDialog->findChild<QSpinBox*>(QStringLiteral("fissionDialogueOptionIntelligence"));
        auto* reaction = optionDialog->findChild<QComboBox*>(QStringLiteral("fissionDialogueOptionReaction"));
        auto* buttons = optionDialog->findChild<QDialogButtonBox*>();
        if (text == nullptr || target == nullptr || intelligence == nullptr || reaction == nullptr || buttons == nullptr
            || buttons->button(QDialogButtonBox::Ok) == nullptr) {
            optionDialog->reject();
            return;
        }
        text->setText(QStringLiteral("Goodbye."));
        target->setCurrentText(QStringLiteral("end"));
        intelligence->setValue(0);
        reaction->setCurrentIndex(reaction->findData(static_cast<int>(geck::project::FissionDialogueReaction::Good)));
        optionDialogConfigured = true;
        buttons->button(QDialogButtonBox::Ok)->click();
    });
    addOption->click();
    CHECK(optionDialogConfigured);

    auto* copySnippet = dialog.findChild<QPushButton*>(QStringLiteral("copyFissionDialogueIntegrationButton"));
    REQUIRE(copySnippet != nullptr);
    copySnippet->click();
    const QString snippet = QApplication::clipboard()->text();
    CHECK(snippet.contains(QStringLiteral("#include \"npc_test_dialogue.ssl\"")));
    CHECK(snippet.contains(QStringLiteral("call muck_dialogue_npc_test_talk;")));

    auto* save = dialog.findChild<QPushButton*>(QStringLiteral("saveFissionDialogueButton"));
    REQUIRE(save != nullptr);
    save->click();

    CHECK(readFile(mainSource) == originalSource);
    CHECK(std::filesystem::is_regular_file(root / "text" / "english" / "dialog" / "npc_test.msg"));
    CHECK_FALSE(std::filesystem::exists(root / "dialog" / "npc_test.msg"));
    CHECK(std::filesystem::is_regular_file(root / "scripts" / "npc_test_dialogue.ssl"));
    CHECK(std::filesystem::is_regular_file(root / ".muck" / "fission_dialogue" / "npc_test.json"));
    CHECK(readFile(root / "scripts" / "npc_test_dialogue.ssl").find("muck_dialogue_npc_test_talk") != std::string::npos);

    const auto loaded = geck::project::FissionDialogueProjectStore::load(project, "npc_test", &error);
    REQUIRE(loaded.has_value());
    REQUIRE(loaded->nodes.size() == 1);
    CHECK(loaded->nodes.front().replyText == "Halt! State your business.");
    REQUIRE(loaded->nodes.front().options.size() == 1);
    CHECK(loaded->nodes.front().options.front().text == "Goodbye.");
    CHECK(loaded->nodes.front().options.front().intelligence == 0);
    CHECK(loaded->nodes.front().options.front().reaction == geck::project::FissionDialogueReaction::Good);
}
