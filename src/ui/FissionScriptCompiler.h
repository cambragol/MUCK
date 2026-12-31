#pragma once

#include <string>
#include <vector>

#include "project/Project.h"

namespace geck {

enum class FissionScriptDiagnosticSeverity {
    Error,
    Warning,
    Message
};

struct FissionScriptDiagnostic {
    FissionScriptDiagnosticSeverity severity = FissionScriptDiagnosticSeverity::Message;
    std::string scriptName;
    std::string file;
    int line = -1;
    int column = -1;
    std::string message;
};

struct FissionScriptCompileResult {
    std::string scriptName;
    bool success = false;
    int exitCode = -1;
    std::string output;
    std::string error;
    std::vector<FissionScriptDiagnostic> diagnostics;
};

class FissionScriptCompiler final {
public:
    [[nodiscard]] static FissionScriptCompileResult compile(
        const project::Project& project,
        const std::string& scriptName);
};

} // namespace geck
