#pragma once

#include <filesystem>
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

struct FissionScriptPreprocessResult {
    bool success = false;
    int exitCode = -1;
    std::string output;
    std::string error;
};

class FissionScriptCompiler final {
public:
    /// Runs the bundled compiler's real preprocessor against an external SSL source.
    /// The source is included from a temporary wrapper and is never modified. Resource
    /// macro probes are appended after the source so their active expansions are returned
    /// by the same preprocessor pass.
    [[nodiscard]] static FissionScriptPreprocessResult preprocessForDependencyAnalysis(
        const std::filesystem::path& sourceFile,
        const std::vector<std::filesystem::path>& includeRoots,
        const std::vector<std::string>& resourceSymbols);

    [[nodiscard]] static FissionScriptCompileResult compile(
        const project::Project& project,
        const std::string& scriptName);
};

} // namespace geck
