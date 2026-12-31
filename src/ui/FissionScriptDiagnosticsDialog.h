#pragma once

#include <vector>

#include <QDialog>
#include <QString>

#include "ui/FissionScriptCompiler.h"

namespace geck {

/// Displays structured SSL compiler diagnostics alongside the original output.
class FissionScriptDiagnosticsDialog final : public QDialog {
public:
    FissionScriptDiagnosticsDialog(
        const QString& summary,
        const std::vector<FissionScriptDiagnostic>& diagnostics,
        const QString& compilerOutput,
        QWidget* parent = nullptr);
};

} // namespace geck
