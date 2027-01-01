#include "ProTileWidget.h"

#include <QFormLayout>
#include <QGroupBox>
#include <QLineEdit>
#include <QRegularExpression>
#include <QRegularExpressionValidator>

#include <cstdint>
#include <limits>

namespace geck {
namespace {

QString hexWord(uint32_t value)
{
    return QStringLiteral("%1").arg(value, 8, 16, QLatin1Char('0')).toUpper();
}

bool parseHexWord(const QLineEdit* edit, uint32_t& value)
{
    if (edit == nullptr) {
        return false;
    }

    static const QRegularExpression pattern(QStringLiteral("^[0-9A-Fa-f]{1,8}$"));
    const QString text = edit->text().trimmed();
    if (!pattern.match(text).hasMatch()) {
        return false;
    }

    bool ok = false;
    const uint parsed = text.toUInt(&ok, 16);
    if (!ok) {
        return false;
    }

    value = parsed;
    return true;
}

} // namespace

ProTileWidget::ProTileWidget(resource::GameResources& resources, QWidget* parent)
    : ProTabWidget(resources, parent)
{
    setupUI();
}

void ProTileWidget::setupUI()
{
    auto* tileGroup = createStandardGroupBox(tr("Tile Properties"));
    auto* tileLayout = createStandardFormLayout();

    _materialIdCombo = createMaterialComboBox(
        tr("FISSION TileProto material enum. Unknown values are preserved."));
    _materialIdCombo->setObjectName(QStringLiteral("tileMaterialCombo"));
    tileLayout->addRow(tr("Material:"), _materialIdCombo);
    connectComboBox(_materialIdCombo);

    _extendedFlagsEdit = new QLineEdit(this);
    _extendedFlagsEdit->setObjectName(QStringLiteral("fissionTileExtendedFlags"));
    _extendedFlagsEdit->setMaxLength(8);
    _extendedFlagsEdit->setValidator(new QRegularExpressionValidator(
        QRegularExpression(QStringLiteral("[0-9A-Fa-f]{0,8}")), _extendedFlagsEdit));
    _extendedFlagsEdit->setToolTip(tr(
        "Raw 32-bit FISSION TileProto.extendedFlags word. FISSION initializes LOOK (0x00002000); "
        "no additional TILE-specific bit meanings are defined in the target source. Unknown bits are preserved."));
    tileLayout->addRow(tr("Extended Flags (hex):"), _extendedFlagsEdit);
    connect(_extendedFlagsEdit, &QLineEdit::textChanged, this, &ProTileWidget::onFieldChanged);

    _scriptIdEdit = createSpinBox(std::numeric_limits<int>::min(), std::numeric_limits<int>::max(),
        tr("FISSION signed tile script program index. -1 means no script."));
    _scriptIdEdit->setObjectName(QStringLiteral("fissionTileScriptId"));
    _scriptIdLabel = new QLabel(tr("Script SID:"), this);
    tileLayout->addRow(_scriptIdLabel, _scriptIdEdit);
    connectSpinBox(_scriptIdEdit);
    _scriptIdEdit->setVisible(false);
    _scriptIdLabel->setVisible(false);

    addLayoutToGroupBox(tileGroup, tileLayout);
    _mainLayout->addWidget(tileGroup);
    _mainLayout->addStretch();
}

void ProTileWidget::loadFromPro(const std::shared_ptr<Pro>& pro)
{
    if (!pro || !canHandle(pro)) {
        return;
    }

    _tileData = pro->tileData;
    setComboIndexSafe(_materialIdCombo, _tileData.materialId);
    _extendedFlagsEdit->setText(hexWord(_tileData.extendedFlags));
    _scriptIdEdit->setValue(static_cast<int32_t>(_tileData.SID));
}

void ProTileWidget::saveToPro(std::shared_ptr<Pro>& pro)
{
    if (!pro || !canHandle(pro) || !hasValidExtendedFlags()) {
        return;
    }

    pro->tileData.materialId = static_cast<uint32_t>(getComboIndex(
        _materialIdCombo, static_cast<int64_t>(_tileData.materialId)));
    parseHexWord(_extendedFlagsEdit, pro->tileData.extendedFlags);
    if (_fissionProjectMode) {
        pro->tileData.SID = static_cast<uint32_t>(static_cast<int32_t>(_scriptIdEdit->value()));
    }
}

void ProTileWidget::setFissionProjectMode(bool enabled)
{
    _fissionProjectMode = enabled;
    if (_scriptIdEdit) {
        _scriptIdEdit->setVisible(enabled);
    }
    if (_scriptIdLabel) {
        _scriptIdLabel->setVisible(enabled);
    }
}

bool ProTileWidget::canHandle(const std::shared_ptr<Pro>& pro) const
{
    return pro && pro->type() == Pro::OBJECT_TYPE::TILE;
}

QString ProTileWidget::getTabLabel() const
{
    return tr("Tile");
}

bool ProTileWidget::hasValidExtendedFlags() const
{
    uint32_t ignored = 0;
    return parseHexWord(_extendedFlagsEdit, ignored);
}

} // namespace geck
