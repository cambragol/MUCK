#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace geck::fission {

enum class FissionScriptDependencyKind {
    Prototype,
    GlobalVariable,
    MapVariable,
    Map,
    Script,
    Message,
    CombatAi,
    Quest,
};

struct FissionScriptDependencyLocation {
    std::filesystem::path file;
    std::size_t line = 0;
};

struct FissionScriptInclude {
    enum class Status {
        Resolved,
        Missing,
        Ambiguous,
        OutsideSourceRoots,
        UnsupportedDirective,
    };

    std::filesystem::path includingFile;
    std::filesystem::path resolvedFile;
    std::string requestedPath;
    std::size_t line = 0;
    Status status = Status::Missing;
};

struct FissionScriptDependencyReference {
    std::string symbol;
    FissionScriptDependencyKind kind = FissionScriptDependencyKind::Prototype;
    std::vector<FissionScriptDependencyLocation> locations;
    std::string definitionExpression;
    std::filesystem::path definitionFile;
    std::size_t definitionLine = 0;
    std::optional<std::int64_t> numericValue;
};

struct FissionScriptDependencyAnalysisOptions {
    std::size_t maximumFiles = 2048;
    std::size_t maximumFileBytes = 4 * 1024 * 1024;
    std::size_t maximumTotalBytes = 32 * 1024 * 1024;
};

/// Read-only source inspection for FISSION SSL scripts. This discovers include files
/// and symbolic resource references but deliberately does not modify source, compile
/// bytecode, or claim that the references are compatible with a target project.
struct FissionScriptDependencyAnalysis {
    std::filesystem::path sourceFile;
    std::filesystem::path sourceRoot;
    bool sourceReadable = false;
    bool complete = false; // All discovered literal includes were resolved; no target validation is implied.
    bool hasConditionalCompilation = false; // #if/#ifdef branches are inventoried but not evaluated.
    std::size_t filesVisited = 0;
    std::size_t totalBytes = 0;
    std::vector<FissionScriptInclude> includes;
    std::vector<FissionScriptDependencyReference> dependencies;
    std::vector<std::string> warnings;
};

class FissionScriptDependencyAnalyzer final {
public:
    [[nodiscard]] static FissionScriptDependencyAnalysis analyze(
        const std::filesystem::path& sourceFile,
        const std::filesystem::path& sourceRoot,
        const std::vector<std::filesystem::path>& additionalIncludeRoots = {},
        const FissionScriptDependencyAnalysisOptions& options = {});
};

[[nodiscard]] const char* fissionScriptDependencyKindName(FissionScriptDependencyKind kind) noexcept;

} // namespace geck::fission
