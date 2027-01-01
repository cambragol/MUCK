#include "ProWallWidget.h"

#include "ui/theme/ThemeManager.h"

#include <QFormLayout>
#include <QGroupBox>
#include <QLineEdit>
#include <QRegularExpression>
#include <QRegularExpressionValidator>

#include <climits>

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

ProWallWidget::ProWallWidget(resource::GameResources& resources, QWidget* parent)
    : ProTabWidget(resources, parent)
{
    setupUI();
}

void ProWallWidget::setupUI()
{
    auto* wallGroup = createStandardGroupBox(tr("Wall Properties"));
    wallGroup->setStyleSheet(ui::theme::styles::boldGroupBox());
    auto* wallLayout = createStandardFormLayout();
    addLayoutToGroupBox(wallGroup, wallLayout);

    _materialIdCombo = createMaterialComboBox(tr("FISSION material enum for this wall."));
    _materialIdCombo->setObjectName(QStringLiteral("wallMaterialCombo"));
    wallLayout->addRow(tr("Material:"), _materialIdCombo);

    _scriptSidEdit = createSpinBox(INT_MIN, INT_MAX,
        tr("FISSION signed script program index. -1 means no script."));
    _scriptSidEdit->setObjectName(QStringLiteral("wallScriptSidEdit"));
    wallLayout->addRow(tr("Script SID:"), _scriptSidEdit);

    _extendedFlagsEdit = new QLineEdit(this);
    _extendedFlagsEdit->setObjectName(QStringLiteral("wallExtendedFlagsEdit"));
    _extendedFlagsEdit->setMaxLength(8);
    _extendedFlagsEdit->setValidator(new QRegularExpressionValidator(
        QRegularExpression(QStringLiteral("[0-9A-Fa-f]{0,8}")), _extendedFlagsEdit));
    _extendedFlagsEdit->setToolTip(tr(
        "Raw 32-bit FISSION WallProto.extendedFlags word. Known bits: 0x00002000 LOOK, "
        "0x08000000 HIDDEN, 0x10000000 NORTH_CORNER, 0x20000000 SOUTH_CORNER, "
        "0x40000000 EAST_CORNER, and 0x80000000 WEST_CORNER. Corner flags affect "
        "wall visibility and occlusion. Unknown bits are preserved."));
    wallLayout->addRow(tr("Extended Flags (hex):"), _extendedFlagsEdit);
    connect(_extendedFlagsEdit, &QLineEdit::textChanged, this, &ProWallWidget::onFieldChanged);

    _mainLayout->addWidget(wallGroup);
    _mainLayout->addStretch();
}

void ProWallWidget::loadFromPro(const std::shared_ptr<Pro>& pro)
{
    if (!canHandle(pro)) {
        return;
    }

    _wallData = pro->wallData;
    setComboIndexSafe(_materialIdCombo, _wallData.materialId);
    _scriptSidEdit->setValue(static_cast<int32_t>(pro->commonItemData.SID));
    _extendedFlagsEdit->setText(hexWord(pro->commonItemData.flagsExt));
}

void ProWallWidget::saveToPro(std::shared_ptr<Pro>& pro)
{
    if (!canHandle(pro) || !hasValidExtendedFlags()) {
        return;
    }

    _wallData.materialId = static_cast<uint32_t>(getComboIndex(_materialIdCombo));
    pro->wallData = _wallData;
    pro->commonItemData.SID = static_cast<uint32_t>(static_cast<int32_t>(_scriptSidEdit->value()));

    uint32_t extendedFlags = 0;
    if (parseHexWord(_extendedFlagsEdit, extendedFlags)) {
        pro->commonItemData.flagsExt = extendedFlags;
    }
}

bool ProWallWidget::canHandle(const std::shared_ptr<Pro>& pro) const
{
    return pro && pro->type() == Pro::OBJECT_TYPE::WALL;
}

QString ProWallWidget::getTabLabel() const
{
    return tr("Wall");
}

bool ProWallWidget::hasValidExtendedFlags() const
{
    uint32_t ignored = 0;
    return parseHexWord(_extendedFlagsEdit, ignored);
}

} // namespace geck
