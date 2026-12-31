#pragma once

#include <string>

#include "project/Project.h"

namespace geck {

struct FissionScriptCompileResult {
    bool success = false;
    int exitCode = -1;
    std::string output;
    std::string error;
};

class FissionScriptCompiler final {
public:
    [[nodiscard]] static FissionScriptCompileResult compile(
        const project::Project& project,
        const std::string& scriptName);
};

} // namespace geck
