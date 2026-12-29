#include <catch2/catch_test_macros.hpp>

#include "ui/dialogs/FrmSelectorDialog.h"
#include "ui/widgets/ObjectPreviewWidget.h"
#include "resource/GameResources.h"
#include "support/ByteWriter.h"
#include "support/Fixtures.h"

#include <filesystem>
#include <fstream>
#include <string>

#include <QComboBox>
#include <QTemporaryDir>
#include <QTreeWidget>
#include <QTreeWidgetItem>

namespace fs = std::filesystem;
using namespace geck;

namespace {

void writeFrm(const fs::path& path)
{
    geck::test::ByteWriter writer;
    writer.be32(4)  // FRM version
        .be16(1)    // FPS
        .be16(0)    // Action frame
        .be16(1);   // Frames per direction

    for (int i = 0; i < Frm::DIRECTIONS; ++i) {
        writer.be16(0);
    }
    for (int i = 0; i < Frm::DIRECTIONS; ++i) {
        writer.be16(0);
    }
    for (int i = 0; i < Frm::DIRECTIONS; ++i) {
        writer.be32(0);
    }

    // One 1x1 frame: 12-byte frame header plus one pixel.
    writer.be32(13)
        .be16(1)    // Width
        .be16(1)    // Height
        .be32(1)    // Pixel count
        .be16(0)    // X offset
        .be16(0)    // Y offset
        .u8(1);     // Pixel index

    fs::create_directories(path.parent_path());
    std::ofstream stream(path, std::ios::binary);
    REQUIRE(stream.is_open());
    const auto& bytes = writer.data();
    stream.write(reinterpret_cast<const char*>(bytes.data()),
        static_cast<std::streamsize>(bytes.size()));
    REQUIRE(stream.good());
}

void writeFile(const fs::path& path, const std::string& contents)
{
    fs::create_directories(path.parent_path());
    std::ofstream stream(path, std::ios::binary);
    REQUIRE(stream.is_open());
    stream << contents;
    REQUIRE(stream.good());
}

QTreeWidgetItem* findCritterSet(QTreeWidget* tree, const QString& name)
{
    if (!tree) {
        return nullptr;
    }
    for (int i = 0; i < tree->topLevelItemCount(); ++i) {
        auto* item = tree->topLevelItem(i);
        if (item->text(0).compare(name, Qt::CaseInsensitive) == 0) {
            return item;
        }
    }
    return nullptr;
}

} // namespace

TEST_CASE("Critter FRM selector presents one entry per art set and previews available animations", "[qt][frm][critter]")
{
    QTemporaryDir temporary;
    REQUIRE(temporary.isValid());

    const fs::path root(temporary.path().toStdString());
    writeFile(root / "art/critters/critters.lst", "fox,0,0\nwolf,0,0\n");
    writeFile(root / "art/critters/critters_testmod.lst", "fissionfox\n");
    fs::copy_file(geck::test::dataPath("color.pal"), root / "color.pal");
    writeFrm(root / "art/critters/foxaa.frm");
    writeFrm(root / "art/critters/foxab.frm");
    writeFrm(root / "art/critters/foxad.frm");
    writeFrm(root / "art/critters/wolfaa.frm");
    writeFrm(root / "art/critters/wolfak.frm");
    writeFrm(root / "art/critters/fissionfoxaa.frm");
    writeFrm(root / "art/critters/fissionfoxab.frm");

    resource::GameResources resources;
    resources.files().addDataPath(root);

    FrmSelectorDialog dialog(resources);
    dialog.setObjectTypeFilter(Frm::FRM_TYPE::CRITTER);

    auto* tree = dialog.findChild<QTreeWidget*>();
    auto* animation = dialog.findChild<QComboBox*>(QStringLiteral("critterPreviewAnimationCombo"));
    auto* preview = dialog.findChild<ObjectPreviewWidget*>(QStringLiteral("critterArtSetPreview"));
    REQUIRE(tree != nullptr);
    REQUIRE(animation != nullptr);
    REQUIRE(preview != nullptr);

    REQUIRE(tree->topLevelItemCount() == 3);
    auto* fox = findCritterSet(tree, QStringLiteral("fox"));
    auto* wolf = findCritterSet(tree, QStringLiteral("wolf"));
    auto* fissionFox = findCritterSet(tree, QStringLiteral("fissionfox"));
    REQUIRE(fox != nullptr);
    REQUIRE(wolf != nullptr);
    REQUIRE(fissionFox != nullptr);
    CHECK(fox->childCount() == 0);
    CHECK(wolf->childCount() == 0);
    CHECK(fissionFox->childCount() == 0);
    CHECK(fox->data(0, Qt::UserRole).toString().endsWith(QStringLiteral("foxaa.frm")));

    tree->setCurrentItem(fox);
    const auto expectedBaseFid = resources.frmResolver().resolveFid("art/critters/foxaa.frm");
    REQUIRE(expectedBaseFid.has_value());
    REQUIRE(dialog.getSelectedFrmPid().has_value());
    CHECK(*dialog.getSelectedFrmPid() == *expectedBaseFid);
    CHECK(dialog.getSelectedFrmPath().ends_with("foxaa.frm"));
    CHECK(animation->findData(QStringLiteral("aa")) >= 0);
    CHECK(animation->findData(QStringLiteral("ab")) >= 0);
    CHECK(animation->findData(QStringLiteral("ad")) >= 0);
    CHECK(animation->findData(QStringLiteral("ak")) == -1);

    const int runningIndex = animation->findData(QStringLiteral("ad"));
    REQUIRE(runningIndex >= 0);
    animation->setCurrentIndex(runningIndex);
    CHECK(preview->getFrmPath().endsWith(QStringLiteral("art/critters/foxad.frm")));

    const int walkingIndex = animation->findData(QStringLiteral("ab"));
    REQUIRE(walkingIndex >= 0);
    animation->setCurrentIndex(walkingIndex);
    CHECK(preview->getFrmPath().endsWith(QStringLiteral("art/critters/foxab.frm")));

    tree->setCurrentItem(fissionFox);
    const auto fissionBaseFid = resources.frmResolver().resolveFid("art/critters/fissionfoxaa.frm");
    REQUIRE(fissionBaseFid.has_value());
    CHECK((*fissionBaseFid & 0x80000000u) != 0);
    CHECK(FrmSelectorDialog::filterForFid(*fissionBaseFid) == Frm::FRM_TYPE::CRITTER);
    CHECK(FrmSelectorDialog::filterForFid(*fissionBaseFid | 0x20000000u) == Frm::FRM_TYPE::CRITTER);
    REQUIRE(dialog.getSelectedFrmPid().has_value());
    CHECK(*dialog.getSelectedFrmPid() == *fissionBaseFid);
    const int fissionWalkingIndex = animation->findData(QStringLiteral("ab"));
    REQUIRE(fissionWalkingIndex >= 0);
    animation->setCurrentIndex(fissionWalkingIndex);
    CHECK(preview->getFrmPath().endsWith(QStringLiteral("art/critters/fissionfoxab.frm")));
}
