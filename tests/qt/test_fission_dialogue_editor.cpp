#include <catch2/catch_test_macros.hpp>

#include "project/FissionDialogueProjectStore.h"
#include "project/FissionGameContentProject.h"
#include "project/Project.h"
#include "resource/GameResources.h"
#include "ui/dialogs/FissionDialogueEditorDialog.h"
#include "ui/dialogs/FissionDialoguePreviewAssets.h"

#include <QApplication>
#include <QByteArray>
#include <QClipboard>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QLineEdit>
#include <QLabel>
#include <QPushButton>
#include <QSize>
#include <QTemporaryDir>
#include <QTimer>
#include <QSpinBox>

#include <cstdint>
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

void writeBe16(QByteArray& bytes, qsizetype offset, uint16_t value)
{
    bytes[offset] = static_cast<char>((value >> 8) & 0xFF);
    bytes[offset + 1] = static_cast<char>(value & 0xFF);
}

void writeBe32(QByteArray& bytes, qsizetype offset, uint32_t value)
{
    bytes[offset] = static_cast<char>((value >> 24) & 0xFF);
    bytes[offset + 1] = static_cast<char>((value >> 16) & 0xFF);
    bytes[offset + 2] = static_cast<char>((value >> 8) & 0xFF);
    bytes[offset + 3] = static_cast<char>(value & 0xFF);
}

QByteArray makeTestFontAaf()
{
    QByteArray bytes(2064, '\0');
    bytes.replace(0, 4, QByteArrayLiteral("AAFF"));
    writeBe16(bytes, 4, 4);
    writeBe16(bytes, 6, 1);
    writeBe16(bytes, 8, 2);
    writeBe16(bytes, 10, 1);
    constexpr qsizetype glyphA = 12 + 65 * 8;
    writeBe16(bytes, glyphA, 2);
    writeBe16(bytes, glyphA + 2, 2);
    writeBe32(bytes, glyphA + 4, 0);
    bytes[2060] = 0;
    bytes[2061] = 3;
    bytes[2062] = 7;
    bytes[2063] = 1;
    return bytes;
}

} // namespace

TEST_CASE("FISSION dialogue preview parses the native AAF font atlas", "[qt][project][fission][dialogue][preview]")
{
    QByteArray bytes = makeTestFontAaf();

    QString error;
    const auto font = geck::parseFissionDialogueFontAaf(bytes, &error);
    REQUIRE(font.has_value());
    CHECK(font->maxHeight == 4);
    CHECK(font->cellWidth == 2);
    CHECK(font->letterSpacing == 1);
    CHECK(font->wordSpacing == 2);
    CHECK(font->lineSpacing == 1);
    CHECK(font->widths[65] == 2);
    CHECK(font->sheet.size() == QSize(32, 64));
    CHECK(font->sheet.pixelColor(2, 18).alpha() == 0);
    CHECK(font->sheet.pixelColor(3, 18).alpha() > 0);
    CHECK(font->sheet.pixelColor(2, 19).alpha() == 255);

    bytes[0] = 'X';
    CHECK_FALSE(geck::parseFissionDialogueFontAaf(bytes).has_value());
}

TEST_CASE("FISSION dialogue preview loads Fallout interface, head and background art from project resources",
    "[qt][project][fission][dialogue][preview]")
{
    QTemporaryDir temporary;
    REQUIRE(temporary.isValid());
    const std::filesystem::path root(temporary.path().toStdString());
    const std::filesystem::path fixture(GECK_TEST_DATA_DIR);

    auto copyFixture = [&](const std::filesystem::path& target) {
        std::filesystem::create_directories(target.parent_path());
        std::filesystem::copy_file(fixture / "flower.frm", target, std::filesystem::copy_options::overwrite_existing);
    };
    copyFixture(root / "art/intrface/hr_alltlk.frm");
    copyFixture(root / "art/intrface/di_talk2.frm");
    copyFixture(root / "art/heads/test_guardnf0.frm");
    copyFixture(root / "art/heads/test_guardgf0.frm");
    copyFixture(root / "art/heads/test_guardbf0.frm");
    copyFixture(root / "art/backgrnd/test_background.frm");
    std::filesystem::create_directories(root / "art/intrface");
    {
        std::ofstream list(root / "art/intrface/intrface.lst", std::ios::binary);
        for (int index = 0; index < 103; ++index) list << "unused" << index << ".frm\n";
        list << "hr_alltlk.frm\n";
    }
    std::filesystem::create_directories(root / "text/english");
    {
        const QByteArray font = makeTestFontAaf();
        std::ofstream output(root / "text/english/font1.aaf", std::ios::binary);
        output.write(font.constData(), static_cast<std::streamsize>(font.size()));
    }
    std::filesystem::copy_file(fixture / "color.pal", root / "color.pal");

    geck::resource::GameResources resources;
    resources.files().addDataPath(root);
    geck::project::FissionHeadDefinition head;
    head.assetName = "test_guard";
    head.neutralFidgetCount = 0;
    head.staticBackground = "test_background";

    const auto assets = geck::loadFissionDialoguePreviewAssets(resources, &head);
    CHECK(assets.screenLoaded);
    CHECK(assets.panelLoaded);
    CHECK(assets.fontLoaded);
    CHECK(assets.headLoaded);
    CHECK(assets.backdropLoaded);
    CHECK(assets.colors.value(QStringLiteral("reply")) == QColor(0x3C, 0xF8, 0x00));
    CHECK(assets.colors.value(QStringLiteral("good_hover")) == QColor(0xC4, 0x60, 0xA8));
    CHECK(assets.screen.size() == QSize(640, 480));
    CHECK(assets.head.size() == QSize(388, 200));

    geck::DialogueScreenWidget screen;
    screen.setArt(assets.screen, assets.font, assets.colors);
    screen.setBackdrop(assets.backdrop);
    screen.setHeadFrame(assets.head);
    CHECK(screen.render().size() == QSize(640, 480));

    const auto goodAssets = geck::loadFissionDialoguePreviewAssets(
        resources, &head, geck::FissionDialoguePreviewReaction::Good);
    const auto badAssets = geck::loadFissionDialoguePreviewAssets(
        resources, &head, geck::FissionDialoguePreviewReaction::Bad);
    CHECK(goodAssets.headLoaded);
    CHECK(badAssets.headLoaded);

    copyFixture(root / "art/heads/test_guardnf1.frm");
    std::filesystem::remove(root / "art/heads/test_guardnf0.frm");
    resources.files().refresh();
    head.neutralFidgetCount = 1;
    const auto sonoraAssets = geck::loadFissionDialoguePreviewAssets(resources, &head);
    CHECK(sonoraAssets.headLoaded);
}


TEST_CASE("FISSION Dialogue Studio can author message data for a compiled-only target script", "[qt][project][fission][dialogue][compiled-only]")
{
    QTemporaryDir temporary;
    REQUIRE(temporary.isValid());
    const std::filesystem::path root = std::filesystem::path(temporary.path().toStdString()) / "CompiledOnlyDialogueProject";
    auto project = geck::project::Project::create(makeDialogueEditorDescriptor(), root);
    std::string error;
    REQUIRE(project.createWorkspace(&error));

    geck::FissionDialogueEditorDialog dialog(project, "vanilla_guard", 37, QStringLiteral("Vanilla Guard"));
    REQUIRE(dialog.isReady());
    CHECK_FALSE(std::filesystem::exists(root / "scripts" / "vanilla_guard.ssl"));
    const auto* status = dialog.findChild<QLabel*>(QStringLiteral("fissionDialogueStatus"));
    REQUIRE(status != nullptr);
    CHECK(status->text().contains(QStringLiteral("No editable SSL source")));

    // A new conversation starts with an intentionally empty reply. The native
    // MSG serializer requires actual reply text, so populate it before saving.
    auto* reply = dialog.findChild<QLineEdit*>(QStringLiteral("fissionDialogueReplyText"));
    REQUIRE(reply != nullptr);
    reply->setText(QStringLiteral("I am on guard duty."));

    auto* save = dialog.findChild<QPushButton*>(QStringLiteral("saveFissionDialogueButton"));
    REQUIRE(save != nullptr);
    save->click();

    const auto* saveStatus = dialog.findChild<QLabel*>(QStringLiteral("fissionDialogueStatus"));
    REQUIRE(saveStatus != nullptr);
    CHECK(saveStatus->text().contains(QStringLiteral("Saved project dialogue")));
    CHECK(std::filesystem::is_regular_file(root / "text" / "english" / "dialog" / "vanilla_guard.msg"));
    CHECK(std::filesystem::is_regular_file(root / "scripts" / "vanilla_guard_dialogue.ssl"));
    CHECK_FALSE(std::filesystem::exists(root / "scripts" / "vanilla_guard.ssl"));
}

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
    auto* previewReaction = dialog.findChild<QComboBox*>(QStringLiteral("fissionDialoguePreviewReaction"));
    REQUIRE(previewReaction != nullptr);
    CHECK(previewReaction->currentText() == QStringLiteral("Neutral"));
    CHECK_FALSE(previewReaction->isEnabled());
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
