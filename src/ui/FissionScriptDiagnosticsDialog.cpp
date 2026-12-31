#include "FissionScriptDiagnosticsDialog.h"

#include <QDialogButtonBox>
#include <QFontDatabase>
#include <QHeaderView>
#include <QLabel>
#include <QPlainTextEdit>
#include <QTreeWidget>
#include <QTreeWidgetItem>
#include <QVBoxLayout>

namespace geck {
namespace {

QString severityText(FissionScriptDiagnosticSeverity severity)
{
    switch (severity) {
    case FissionScriptDiagnosticSeverity::Error:
        return QObject::tr("Error");
    case FissionScriptDiagnosticSeverity::Warning:
        return QObject::tr("Warning");
    case FissionScriptDiagnosticSeverity::Message:
        return QObject::tr("Message");
    }
    return QObject::tr("Diagnostic");
}

QString fromUtf8(const std::string& value)
{
    return QString::fromUtf8(value.data(), static_cast<qsizetype>(value.size()));
}

} // namespace

FissionScriptDiagnosticsDialog::FissionScriptDiagnosticsDialog(
    const QString& summary,
    const std::vector<FissionScriptDiagnostic>& diagnostics,
    const QString& compilerOutput,
    QWidget* parent)
    : QDialog(parent)
{
    setWindowTitle(tr("FISSION Script Diagnostics"));
    resize(960, 560);

    auto* layout = new QVBoxLayout(this);
    auto* summaryLabel = new QLabel(summary, this);
    summaryLabel->setObjectName(QStringLiteral("fissionScriptDiagnosticsSummary"));
    summaryLabel->setWordWrap(true);
    layout->addWidget(summaryLabel);

    auto* tree = new QTreeWidget(this);
    tree->setObjectName(QStringLiteral("fissionScriptDiagnosticsTree"));
    tree->setColumnCount(6);
    tree->setHeaderLabels({ tr("Severity"), tr("Script"), tr("File"), tr("Line"), tr("Column"), tr("Description") });
    tree->setRootIsDecorated(false);
    tree->setAlternatingRowColors(true);
    tree->setSortingEnabled(false);
    // Keep every column user-resizable, but let the description column consume the
    // remaining viewport so long diagnostics are not pushed beyond the visible table.
    tree->header()->setSectionResizeMode(QHeaderView::Interactive);
    tree->header()->setStretchLastSection(true);
    tree->header()->resizeSection(0, 84);
    tree->header()->resizeSection(1, 120);
    tree->header()->resizeSection(2, 180);
    tree->header()->resizeSection(3, 58);
    tree->header()->resizeSection(4, 60);
    tree->header()->resizeSection(5, 340);
    for (const FissionScriptDiagnostic& diagnostic : diagnostics) {
        auto* item = new QTreeWidgetItem(tree);
        item->setText(0, severityText(diagnostic.severity));
        item->setText(1, fromUtf8(diagnostic.scriptName));
        item->setText(2, diagnostic.file.empty() ? tr("Compiler") : fromUtf8(diagnostic.file));
        item->setText(3, diagnostic.line >= 0 ? QString::number(diagnostic.line) : QString());
        item->setText(4, diagnostic.column >= 0 ? QString::number(diagnostic.column) : QString());
        item->setText(5, fromUtf8(diagnostic.message));
        item->setToolTip(5, fromUtf8(diagnostic.message));
    }
    if (diagnostics.empty()) {
        auto* item = new QTreeWidgetItem(tree);
        item->setText(0, tr("No parsed diagnostics"));
        item->setFirstColumnSpanned(true);
    }
    layout->addWidget(tree, 2);

    auto* outputLabel = new QLabel(tr("Complete compiler output"), this);
    layout->addWidget(outputLabel);
    auto* output = new QPlainTextEdit(this);
    output->setObjectName(QStringLiteral("fissionScriptCompilerOutput"));
    output->setReadOnly(true);
    output->setLineWrapMode(QPlainTextEdit::NoWrap);
    output->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    output->setPlainText(compilerOutput);
    output->setMinimumHeight(130);
    layout->addWidget(output, 1);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttons);
}

} // namespace geck
