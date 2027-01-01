#include "FissionGvarReferences.h"

#include "resource/DataFileSystem.h"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <set>
#include <exception>
#include <sstream>
#include <string>
#include <utility>

namespace geck::fission {
namespace {

bool isWordCharacter(char value)
{
    return std::isalnum(static_cast<unsigned char>(value)) != 0 || value == '_';
}

bool referencesWholeIdentifier(std::string_view line, std::string_view symbol)
{
    if (symbol.empty()) {
        return false;
    }
    for (std::size_t position = line.find(symbol); position != std::string_view::npos;
         position = line.find(symbol, position + 1)) {
        const bool leftBoundary = position == 0 || !isWordCharacter(line[position - 1]);
        const std::size_t after = position + symbol.size();
        const bool rightBoundary = after >= line.size() || !isWordCharacter(line[after]);
        if (leftBoundary && rightBoundary) {
            return true;
        }
    }
    return false;
}

bool isScannableSource(const std::filesystem::path& path)
{
    std::string extension = path.extension().string();
    std::ranges::transform(extension, extension.begin(), [](unsigned char value) {
        return static_cast<char>(std::tolower(value));
    });
    return extension == ".ssl" || extension == ".h";
}

} // namespace

FissionGvarReferenceReport findFissionGvarReferences(
    const resource::DataFileSystem& files,
    std::string_view symbol,
    std::size_t maxReferences)
{
    FissionGvarReferenceReport report;
    if (symbol.empty() || maxReferences == 0) {
        return report;
    }

    std::set<std::string> uniqueSources;
    try {
        for (const std::filesystem::path& path : files.list("*")) {
            if (!isScannableSource(path)) {
                continue;
            }
            const auto bytes = files.readRawBytes(path);
            if (!bytes) {
                continue;
            }

            report.sourcesScanned = true;
            const std::string source(bytes->begin(), bytes->end());
            std::istringstream stream(source);
            std::string line;
            int lineNumber = 0;
            while (std::getline(stream, line)) {
                ++lineNumber;
                const std::size_t comment = line.find("//");
                const std::string_view code(line.data(), comment == std::string::npos ? line.size() : comment);
                if (!referencesWholeIdentifier(code, symbol)) {
                    continue;
                }

                const bool isWrite = code.find("set_global_var") != std::string_view::npos;
                report.references.push_back({
                    path.generic_string(),
                    lineNumber,
                    isWrite ? FissionGvarReferenceKind::Write : FissionGvarReferenceKind::Read,
                    std::move(line),
                });
                if (isWrite) {
                    ++report.setterCount;
                }
                uniqueSources.insert(path.generic_string());
                if (report.references.size() >= maxReferences) {
                    report.truncated = true;
                    report.sourceCount = uniqueSources.size();
                    return report;
                }
            }
        }
    } catch (const std::exception& exception) {
        report.scanError = exception.what();
    } catch (...) {
        report.scanError = "An unknown error interrupted the source scan";
    }

    report.sourceCount = uniqueSources.size();
    return report;
}

} // namespace geck::fission
