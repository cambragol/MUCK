#include "project/FissionProjectResourcePolicy.h"

#include <array>
#include <string>
#include <vector>

namespace geck::project {
namespace {

std::string lowerAscii(std::string_view value)
{
    std::string result;
    result.reserve(value.size());
    for (unsigned char ch : value) {
        if (ch >= 'A' && ch <= 'Z') {
            ch = static_cast<unsigned char>(ch + ('a' - 'A'));
        }
        result.push_back(static_cast<char>(ch));
    }
    return result;
}

std::vector<std::string> splitPath(std::string_view path)
{
    std::string normalized(path);
    for (char& ch : normalized) {
        if (ch == '\\') {
            ch = '/';
        }
    }

    std::vector<std::string> parts;
    std::size_t start = 0;
    while (start < normalized.size()) {
        while (start < normalized.size() && normalized[start] == '/') {
            ++start;
        }
        const std::size_t end = normalized.find('/', start);
        if (start < normalized.size()) {
            const std::size_t length = end == std::string::npos ? normalized.size() - start : end - start;
            parts.push_back(lowerAscii(std::string_view(normalized).substr(start, length)));
        }
        if (end == std::string::npos) {
            break;
        }
        start = end + 1;
    }
    return parts;
}

bool hasExtension(const std::string& filename, std::string_view extension)
{
    return filename.size() >= extension.size()
        && filename.compare(filename.size() - extension.size(), extension.size(), extension) == 0;
}

} // namespace

bool isFissionManagedResourcePath(std::string_view relativePath) noexcept
{
    try {
        const std::vector<std::string> parts = splitPath(relativePath);
        if (parts.size() < 2) {
            return false;
        }

        static constexpr std::array<std::string_view, 6> protoCategories{
            "items", "critters", "scenery", "walls", "tiles", "misc"
        };
        static constexpr std::array<std::string_view, 11> artCategories{
            "items", "critters", "scenery", "walls", "tiles", "misc",
            "intrface", "inven", "heads", "backgrnd", "skilldex"
        };

        if (parts[0] == "proto" && parts.size() == 3
            && hasExtension(parts[2], ".lst")) {
            for (const std::string_view category : protoCategories) {
                if (parts[1] == category) {
                    return true;
                }
            }
        }

        if (parts[0] == "art" && parts.size() == 3
            && hasExtension(parts[2], ".lst")) {
            for (const std::string_view category : artCategories) {
                if (parts[1] == category) {
                    return true;
                }
            }
        }

        // Script indexes are also generated from the FISSION project model.
        // This protects the upcoming script-authoring flow from importing a
        // base game's global scripts.lst over its generated project list.
        if (parts[0] == "scripts" && hasExtension(parts.back(), ".lst")) {
            return true;
        }

        // Combat-AI definitions are generated from the project's AI packet model.
        if (parts.size() == 2 && parts[0] == "data"
            && parts[1].starts_with("ai_") && hasExtension(parts[1], ".txt")) {
            return true;
        }

        if (parts.size() == 4 && parts[0] == "text" && parts[1] == "english"
            && parts[2] == "game" && hasExtension(parts[3], ".msg")) {
            static constexpr std::array<std::string_view, 6> messagePrefixes{
                "pro_item_", "pro_crit_", "pro_scen_", "pro_wall_", "pro_tile_", "pro_misc_"
            };
            for (const std::string_view prefix : messagePrefixes) {
                if (parts[3].starts_with(prefix)) {
                    return true;
                }
            }
        }

        return false;
    } catch (...) {
        return false;
    }
}

std::filesystem::path canonicalFissionMapResourcePath(const std::filesystem::path& relativePath)
{
    if (relativePath.empty() || relativePath.is_absolute() || relativePath.has_root_name()) {
        return relativePath;
    }

    auto iterator = relativePath.begin();
    if (iterator == relativePath.end() || lowerAscii(iterator->generic_string()) != "maps") {
        return relativePath.lexically_normal();
    }

    std::filesystem::path result("MAPS");
    for (++iterator; iterator != relativePath.end(); ++iterator) {
        result /= *iterator;
    }
    return result.lexically_normal();
}

} // namespace geck::project
