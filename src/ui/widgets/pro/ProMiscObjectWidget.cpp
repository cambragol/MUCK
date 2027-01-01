#include "ProMiscObjectWidget.h"

#include "ui/theme/ThemeManager.h"

#include <QFormLayout>
#include <QGroupBox>
#include <QLabel>
#include <QLineEdit>
#include <QRegularExpression>
#include <QRegularExpressionValidator>
#include <QVBoxLayout>

namespace geck {

ProMiscObjectWidget::ProMiscObjectWidget(resource::GameResources& resources, QWidget* parent)
    : ProTabWidget(resources, parent)
{
    setupUI();
}

void ProMiscObjectWidget::setupUI()
{
    auto* explanation = new QLabel(
        tr("Graphics, lighting and object flags are edited on the Common tab. "
           "The MISC prototype format has one additional field: its extended-flags word."),
        this);
    explanation->setWordWrap(true);
    _mainLayout->addWidget(explanation);

    auto* group = createStandardGroupBox(tr("MISC Prototype Properties"));
    group->setStyleSheet(ui::theme::styles::boldGroupBox());
    auto* form = createStandardFormLayout();
    addLayoutToGroupBox(group, form);

    _extendedFlagsEdit = new QLineEdit(this);
    _extendedFlagsEdit->setObjectName(QStringLiteral("miscObjectExtendedFlagsEdit"));
    _extendedFlagsEdit->setMaxLength(8);
    _extendedFlagsEdit->setValidator(new QRegularExpressionValidator(
        QRegularExpression(QStringLiteral("[0-9A-Fa-f]{1,8}")), _extendedFlagsEdit));
    _extendedFlagsEdit->setToolTip(
        tr("Raw 32-bit MISC extended-flags value, entered as up to eight hexadecimal digits. "
           "MUCK preserves the full word rather than assigning undocumented bit meanings."));
    form->addRow(tr("Extended Flags (hex):"), _extendedFlagsEdit);

    _mainLayout->addWidget(group);
    _mainLayout->addStretch();
}

void ProMiscObjectWidget::loadFromPro(const std::shared_ptr<Pro>& pro)
{
    if (!canHandle(pro)) {
        return;
    }

    _extendedFlagsEdit->setText(
        QString::number(static_cast<qulonglong>(pro->miscObjectData.extendedFlags), 16)
            .rightJustified(8, QLatin1Char('0')).toUpper());
}

void ProMiscObjectWidget::saveToPro(std::shared_ptr<Pro>& pro)
{
    if (!canHandle(pro) || !hasValidExtendedFlags()) {
        return;
    }

    bool ok = false;
    const uint32_t value = _extendedFlagsEdit->text().toUInt(&ok, 16);
    if (ok) {
        pro->miscObjectData.extendedFlags = static_cast<uint32_t>(value);
    }
}

bool ProMiscObjectWidget::canHandle(const std::shared_ptr<Pro>& pro) const
{
    return pro && pro->type() == Pro::OBJECT_TYPE::MISC;
}

QString ProMiscObjectWidget::getTabLabel() const
{
    return tr("Misc");
}

bool ProMiscObjectWidget::hasValidExtendedFlags() const
{
    if (_extendedFlagsEdit == nullptr || !_extendedFlagsEdit->hasAcceptableInput()) {
        return false;
    }

    bool ok = false;
    (void)_extendedFlagsEdit->text().toUInt(&ok, 16);
    return ok;
}

} // namespace geck
