#include "FissionProtoRegistry.h"

#include "FissionIds.h"
#include "resource/DataFileSystem.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <string>
#include <string_view>
#include <utility>

namespace geck::fission {
namespace {

struct ProtoTypeInfo {
    Pro::OBJECT_TYPE type;
    const char* directory;
    const char* listPrefix;
};

constexpr ProtoTypeInfo kProtoTypes[] = {
    { Pro::OBJECT_TYPE::ITEM, "items", "items_" },
    { Pro::OBJECT_TYPE::CRITTER, "critters", "critters_" },
    { Pro::OBJECT_TYPE::SCENERY, "scenery", "scenery_" },
    { Pro::OBJECT_TYPE::WALL, "walls", "walls_" },
    { Pro::OBJECT_TYPE::TILE, "tiles", "tiles_" },
    { Pro::OBJECT_TYPE::MISC, "misc", "misc_" },
};

char asciiLower(char c)
{
    const unsigned char value = static_cast<unsigned char>(c);
    if (value >= 'A' && value <= 'Z') {
        return static_cast<char>(value + ('a' - 'A'));
    }
    return static_cast<char>(value);
}

std::string lowerAscii(std::string_view value)
{
    std::string result;
    result.reserve(value.size());
    for (char c : value) {
        result.push_back(asciiLower(c));
    }
    return result;
}

bool equalsAsciiCaseInsensitive(std::string_view left, std::string_view right)
{
    if (left.size() != right.size()) {
        return false;
    }
    for (std::size_t i = 0; i < left.size(); ++i) {
        if (asciiLower(left[i]) != asciiLower(right[i])) {
            return false;
        }
    }
    return true;
}

std::filesystem::path relativeVfsPath(const std::filesystem::path& path)
{
    std::string value = path.generic_string();
    std::replace(value.begin(), value.end(), '\\', '/');
    while (!value.empty() && value.front() == '/') {
        value.erase(value.begin());
    }
    return std::filesystem::path(value).lexically_normal();
}

bool isModListForType(const std::filesystem::path& path, const ProtoTypeInfo& type)
{
    const std::string expectedParent = std::string("proto/") + type.directory;
    if (path.parent_path().generic_string() != expectedParent) {
        return false;
    }

    const std::string filename = path.filename().string();
    const std::string prefix = type.listPrefix;
    if (filename.compare(0, prefix.size(), prefix) != 0) {
        return false;
    }

    const std::size_t dot = filename.find_last_of('.');
    return dot != std::string::npos && equalsAsciiCaseInsensitive(
        std::string_view(filename).substr(dot), ".lst");
}

std::string modNameFromListFilename(const std::filesystem::path& listPath, const ProtoTypeInfo& type)
{
    const std::string filename = listPath.filename().string();
    const std::string prefix = type.listPrefix;
    const std::size_t dot = filename.find_last_of('.');
    if (dot == std::string::npos || dot <= prefix.size()) {
        return {};
    }

    // FISSION stores the mod name in a 64-byte buffer and rejects names that
    // would not fit, including the terminating NUL.
    const std::size_t length = dot - prefix.size();
    if (length == 0 || length >= 64) {
        return {};
    }

    return filename.substr(prefix.size(), length);
}

std::string protoNameFromLineToken(std::string_view token)
{
    // FISSION copies the first token into char proto_name[128].
    if (token.size() > 127) {
        token = token.substr(0, 127);
    }

    std::string name(token);
    if (name.size() >= 4) {
        const std::string_view extension(name.data() + name.size() - 4, 4);
        if (extension == ".pro" || extension == ".PRO") {
            name.resize(name.size() - 4);
        }
    }
    while (!name.empty() && std::isspace(static_cast<unsigned char>(name.back()))) {
        name.pop_back();
    }
    return name;
}

void parseOverrideOptions(std::string_view line, std::size_t position, FissionProtoOverrides& overrides)
{
    while (position < line.size()) {
        while (position < line.size() && std::isspace(static_cast<unsigned char>(line[position]))) {
            ++position;
        }
        if (position >= line.size()) {
            break;
        }

        const std::size_t equals = line.find('=', position);
        if (equals == std::string_view::npos) {
            while (position < line.size() && !std::isspace(static_cast<unsigned char>(line[position]))) {
                ++position;
            }
            continue;
        }

        std::size_t keyEnd = equals;
        while (keyEnd > position && std::isspace(static_cast<unsigned char>(line[keyEnd - 1]))) {
            --keyEnd;
        }
        const std::string_view key = line.substr(position, keyEnd - position);

        std::size_t valueStart = equals + 1;
        while (valueStart < line.size() && std::isspace(static_cast<unsigned char>(line[valueStart]))) {
            ++valueStart;
        }
        std::size_t valueEnd = valueStart;
        while (valueEnd < line.size() && !std::isspace(static_cast<unsigned char>(line[valueEnd]))) {
            ++valueEnd;
        }

        const std::string value(line.substr(valueStart, valueEnd - valueStart));
        const int parsed = std::atoi(value.c_str()); // FISSION uses atoi for these fields.
        if (key == "fid") {
            overrides.fid = parsed;
        } else if (key == "inventory_fid") {
            overrides.inventoryFid = parsed;
        } else if (key == "ai") {
            overrides.aiPacket = parsed;
        } else if (key == "script") {
            overrides.script = parsed;
        } else if (key == "male_fid") {
            overrides.maleFid = parsed;
        } else if (key == "female_fid") {
            overrides.femaleFid = parsed;
        }

        position = valueEnd;
        if (position < line.size()) {
            ++position;
        }
    }
}

} // namespace

FissionProtoRegistryReport FissionProtoRegistry::rebuild(const resource::DataFileSystem& files)
{
    clear();
    FissionProtoRegistryReport report;

    const std::vector<std::filesystem::path> allFiles = files.list("*");

    for (const ProtoTypeInfo& type : kProtoTypes) {
        std::vector<std::filesystem::path> listPaths;
        for (const std::filesystem::path& path : allFiles) {
            const std::filesystem::path relativePath = relativeVfsPath(path);
            if (isModListForType(relativePath, type)) {
                listPaths.push_back(relativePath);
            }
        }

        std::sort(listPaths.begin(), listPaths.end(), [](const auto& left, const auto& right) {
            const std::string leftName = lowerAscii(left.filename().string());
            const std::string rightName = lowerAscii(right.filename().string());
            if (leftName != rightName) {
                return leftName < rightName;
            }
            return left.generic_string() < right.generic_string();
        });

        // FISSION's fileNameListInit sorts case-insensitively and removes
        // duplicate list filenames exposed by multiple mounted data sources.
        std::vector<std::filesystem::path> uniqueListPaths;
        std::string previousFilename;
        for (const auto& path : listPaths) {
            const std::string filename = lowerAscii(path.filename().string());
            if (filename == previousFilename) {
                continue;
            }
            previousFilename = filename;
            uniqueListPaths.push_back(path);
        }

        for (const std::filesystem::path& listPath : uniqueListPaths) {
            ++report.listFilesScanned;
            const std::string modName = modNameFromListFilename(listPath, type);
            if (modName.empty()) {
                continue;
            }

            const auto listBytes = files.readRawBytes(listPath);
            if (!listBytes) {
                ++report.unreadableListFiles;
                continue;
            }

            const std::string contents(listBytes->begin(), listBytes->end());
            std::size_t lineStart = 0;
            int messageOffset = 0;

            while (lineStart <= contents.size()) {
                const std::size_t newline = contents.find('\n', lineStart);
                const std::size_t lineEnd = newline == std::string::npos ? contents.size() : newline;
                std::string_view line(contents.data() + lineStart, lineEnd - lineStart);
                if (!line.empty() && line.back() == '\r') {
                    line.remove_suffix(1);
                }

                if (!line.empty() && line.front() != '#' && line.front() != ';') {
                    std::size_t tokenStart = 0;
                    while (tokenStart < line.size() && std::isspace(static_cast<unsigned char>(line[tokenStart]))) {
                        ++tokenStart;
                    }

                    if (tokenStart < line.size()) {
                        std::size_t tokenEnd = tokenStart;
                        while (tokenEnd < line.size() && !std::isspace(static_cast<unsigned char>(line[tokenEnd]))) {
                            ++tokenEnd;
                        }

                        const std::string protoName = protoNameFromLineToken(line.substr(tokenStart, tokenEnd - tokenStart));
                        if (!protoName.empty()) {
                            const std::filesystem::path protoPath = listPath.parent_path() / (protoName + ".pro");
                            if (!files.exists(protoPath)) {
                                ++report.missingProtoFiles;
                            } else {
                                const uint32_t pid = makeProtoPid(modName, protoName, type.type);
                                const auto existing = _byPid.find(pid);
                                if (existing != _byPid.end()) {
                                    const FissionProtoEntry& first = _entries[existing->second];
                                    report.collisions.push_back({
                                        pid,
                                        first.modName,
                                        first.protoName,
                                        modName,
                                        protoName,
                                    });
                                } else {
                                    FissionProtoEntry entry;
                                    entry.pid = pid;
                                    entry.type = type.type;
                                    entry.modName = modName;
                                    entry.protoName = protoName;
                                    entry.listPath = listPath;
                                    entry.protoPath = protoPath;
                                    entry.messageOffset = messageOffset;
                                    parseOverrideOptions(line, tokenEnd, entry.overrides);

                                    _byPid.emplace(pid, _entries.size());
                                    _entries.push_back(std::move(entry));
                                    ++messageOffset;
                                    ++report.entriesLoaded;
                                }
                            }
                        }
                    }
                }

                if (newline == std::string::npos) {
                    break;
                }
                lineStart = newline + 1;
            }
        }
    }

    return report;
}

const FissionProtoEntry* FissionProtoRegistry::findByPid(uint32_t pid) const noexcept
{
    const auto found = _byPid.find(pid);
    return found == _byPid.end() ? nullptr : &_entries[found->second];
}

const FissionProtoEntry* FissionProtoRegistry::findByName(
    std::string_view modName,
    std::string_view protoName,
    Pro::OBJECT_TYPE type) const noexcept
{
    if (modName.empty() || protoName.empty()) {
        return nullptr;
    }

    try {
        const uint32_t pid = makeProtoPid(modName, protoName, type);
        const FissionProtoEntry* entry = findByPid(pid);
        if (entry == nullptr
            || !equalsAsciiCaseInsensitive(entry->modName, modName)
            || !equalsAsciiCaseInsensitive(entry->protoName, protoName)) {
            return nullptr;
        }
        return entry;
    } catch (...) {
        return nullptr;
    }
}

const std::vector<FissionProtoEntry>& FissionProtoRegistry::entries() const noexcept
{
    return _entries;
}

void FissionProtoRegistry::clear() noexcept
{
    _entries.clear();
    _byPid.clear();
}

} // namespace geck::fission
