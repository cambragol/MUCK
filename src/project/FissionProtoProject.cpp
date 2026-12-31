#include "project/FissionProtoProject.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <sstream>
#include <string>
#include <unordered_set>
#include <utility>

namespace geck::project {
namespace {

struct ProtoTypeInfo {
    FissionProtoType type;
    std::string_view directory;
    std::string_view listPrefix;
    std::string_view messagePrefix;
};

constexpr std::array<ProtoTypeInfo, 6> kProtoTypes{{
    { FissionProtoType::Item, "items", "items_", "pro_item_" },
    { FissionProtoType::Critter, "critters", "critters_", "pro_crit_" },
    { FissionProtoType::Scenery, "scenery", "scenery_", "pro_scen_" },
    { FissionProtoType::Wall, "walls", "walls_", "pro_wall_" },
    { FissionProtoType::Tile, "tiles", "tiles_", "pro_tile_" },
    { FissionProtoType::Misc, "misc", "misc_", "pro_misc_" },
}};

void setError(std::string* error, std::string message)
{
    if (error != nullptr) {
        *error = std::move(message);
    }
}

const ProtoTypeInfo* findType(FissionProtoType type)
{
    const auto found = std::find_if(kProtoTypes.begin(), kProtoTypes.end(), [type](const ProtoTypeInfo& info) {
        return info.type == type;
    });
    return found == kProtoTypes.end() ? nullptr : &*found;
}

bool isAsciiNameCharacter(char value) noexcept
{
    const unsigned char c = static_cast<unsigned char>(value);
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')
        || (c >= '0' && c <= '9') || c == '_';
}

std::string lowerAscii(std::string_view value)
{
    std::string result;
    result.reserve(value.size());
    for (unsigned char c : value) {
        if (c >= 'A' && c <= 'Z') {
            c += 'a' - 'A';
        }
        result.push_back(static_cast<char>(c));
    }
    return result;
}

bool validProtoName(std::string_view value)
{
    return !value.empty() && value.size() <= 127
        && std::all_of(value.begin(), value.end(), isAsciiNameCharacter);
}

bool validMessageText(std::string_view value, bool allowEmpty)
{
    return (allowEmpty || !value.empty()) && value.size() < 1024
        && value.find_first_of("\r\n}") == std::string_view::npos;
}

void addIssue(
    std::vector<FissionProtoProjectIssue>& issues,
    std::string field,
    std::string message)
{
    issues.push_back({ FissionProtoProjectIssue::Severity::Error, std::move(field), std::move(message) });
}

void appendOverride(std::ostringstream& out, std::string_view key, const std::optional<int>& value)
{
    if (value) {
        out << ' ' << key << '=' << *value;
    }
}

std::string serializeList(
    const FissionProtoProject& protoProject,
    FissionProtoType type)
{
    std::ostringstream out;
    for (const FissionProtoDefinition& proto : protoProject.prototypes) {
        if (proto.type != type) {
            continue;
        }
        out << proto.protoName;
        appendOverride(out, "fid", proto.overrides.fid);
        appendOverride(out, "inventory_fid", proto.overrides.inventoryFid);
        appendOverride(out, "ai", proto.overrides.aiPacket);
        appendOverride(out, "script", proto.overrides.script);
        appendOverride(out, "male_fid", proto.overrides.maleFid);
        appendOverride(out, "female_fid", proto.overrides.femaleFid);
        out << '\n';
    }
    return out.str();
}

std::string serializeMessages(
    const FissionProtoProject& protoProject,
    FissionProtoType type)
{
    std::ostringstream out;
    int offset = 0;
    for (const FissionProtoDefinition& proto : protoProject.prototypes) {
        if (proto.type != type) {
            continue;
        }
        out << '{' << offset++ << "}{}{" << proto.displayName << "}\n";
        out << '{' << offset++ << "}{}{" << proto.description << "}\n";
    }
    return out.str();
}

} // namespace

std::string makeFissionProtoName(std::string_view sourceStem)
{
    std::string result;
    result.reserve(std::min<std::size_t>(sourceStem.size(), 127));
    for (unsigned char ch : sourceStem) {
        const bool valid = (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z')
            || (ch >= '0' && ch <= '9') || ch == '_';
        if (valid) {
            if (result.size() < 127) {
                result.push_back(static_cast<char>(ch));
            }
        } else if (!result.empty() && result.back() != '_' && result.size() < 127) {
            result.push_back('_');
        }
        if (result.size() == 127) {
            break;
        }
    }
    while (!result.empty() && result.back() == '_') {
        result.pop_back();
    }
    if (result.empty()) {
        result = "imported_object";
    }
    return result;
}

std::optional<std::string> fissionProtoRelativePath(
    FissionProtoType type,
    std::string_view protoName)
{
    const ProtoTypeInfo* info = findType(type);
    if (info == nullptr || !validProtoName(protoName)) {
        return std::nullopt;
    }
    return "proto/" + std::string(info->directory) + "/" + std::string(protoName) + ".pro";
}

std::optional<std::string> fissionProtoListRelativePath(
    std::string_view modName,
    FissionProtoType type)
{
    const ProtoTypeInfo* info = findType(type);
    if (info == nullptr || !isValidFissionModName(std::string(modName))) {
        return std::nullopt;
    }
    return "proto/" + std::string(info->directory) + "/"
        + std::string(info->listPrefix) + std::string(modName) + ".lst";
}

std::optional<std::string> fissionProtoMessagesRelativePath(
    std::string_view modName,
    FissionProtoType type)
{
    const ProtoTypeInfo* info = findType(type);
    if (info == nullptr || !isValidFissionModName(std::string(modName))) {
        return std::nullopt;
    }
    return "text/english/game/" + std::string(info->messagePrefix) + std::string(modName) + ".msg";
}

std::vector<FissionProtoProjectIssue> validateFissionProtoProject(
    const ProjectDescriptor& descriptor,
    const FissionProtoProject& protoProject)
{
    std::vector<FissionProtoProjectIssue> issues;
    const auto descriptorIssues = validateProjectDescriptor(descriptor);
    if (!descriptorIssues.empty()) {
        for (const auto& issue : descriptorIssues) {
            addIssue(issues, issue.field, issue.message);
        }
        return issues;
    }

    const TargetProfile* profile = findTargetProfile(descriptor.target);
    if (profile == nullptr || !profile->supportsFissionRegistries) {
        addIssue(issues, "target", "Prototype authoring is only supported by FISSION project targets");
        return issues;
    }
    if (!isValidFissionModName(descriptor.internalName)) {
        addIssue(issues, "internalName", "FISSION mod names must contain 1-63 ASCII letters, digits or underscores");
    }

    std::array<std::size_t, kProtoTypes.size()> typeCounts{};
    std::unordered_set<std::string> names;
    std::unordered_set<std::string> sourceKeys;

    for (std::size_t index = 0; index < protoProject.prototypes.size(); ++index) {
        const FissionProtoDefinition& proto = protoProject.prototypes[index];
        const std::string field = "prototypes[" + std::to_string(index) + "]";
        const ProtoTypeInfo* info = findType(proto.type);
        if (info == nullptr) {
            addIssue(issues, field + ".type", "Unknown FISSION prototype type");
            continue;
        }

        const std::size_t typeIndex = static_cast<std::size_t>(info - kProtoTypes.data());
        ++typeCounts[typeIndex];
        if (!validProtoName(proto.protoName)) {
            addIssue(issues, field + ".protoName", "Prototype filename must contain 1-127 ASCII letters, digits or underscores");
        } else {
            const std::string uniqueName = std::to_string(static_cast<unsigned>(proto.type)) + ":" + lowerAscii(proto.protoName);
            if (!names.emplace(uniqueName).second) {
                addIssue(issues, field + ".protoName", "Prototype names must be unique within each object type");
            }
        }

        if (!proto.sourceKey.empty()) {
            if (proto.sourceKey.size() > 64) {
                addIssue(issues, field + ".sourceKey", "External source identity cannot exceed 64 characters");
            } else if (!sourceKeys.emplace(proto.sourceKey).second) {
                addIssue(issues, field + ".sourceKey", "An external source object can only be adopted once per project");
            }
        }

        if (proto.omittedScript) {
            const bool supportsScript = proto.type == FissionProtoType::Item
                || proto.type == FissionProtoType::Critter
                || proto.type == FissionProtoType::Scenery
                || proto.type == FissionProtoType::Wall;
            if (!supportsScript) {
                addIssue(issues, field + ".omittedScript", "Only script-capable prototypes can record an omitted script dependency");
            }
            const auto validScriptName = [](std::string_view value) {
                return value.size() <= 13
                    && std::all_of(value.begin(), value.end(), [](unsigned char ch) {
                        return (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z')
                            || (ch >= '0' && ch <= '9') || ch == '_';
                    });
            };
            if (!validScriptName(proto.omittedScript->sourceName)) {
                addIssue(issues, field + ".omittedScript.sourceName", "Source script name must be empty or contain at most 13 ASCII letters, digits or underscores");
            }
            if (proto.omittedScript->reason.empty() || proto.omittedScript->reason.size() > 1024) {
                addIssue(issues, field + ".omittedScript.reason", "Script omission reason must contain 1-1024 characters");
            }
        }

        if (!validMessageText(proto.displayName, false)) {
            addIssue(issues, field + ".displayName", "Display name must contain 1-1023 characters and cannot contain line breaks or a closing brace");
        }
        if (!validMessageText(proto.description, true)) {
            addIssue(issues, field + ".description", "Description cannot exceed 1023 characters or contain line breaks or a closing brace");
        }

        const auto validOverride = [&issues, &field](const std::optional<int>& value, std::string_view name) {
            if (value && *value < 0) {
                addIssue(issues, field + ".overrides." + std::string(name), "Override values must be zero or greater");
            }
        };
        validOverride(proto.overrides.fid, "fid");
        validOverride(proto.overrides.inventoryFid, "inventoryFid");
        validOverride(proto.overrides.aiPacket, "aiPacket");
        validOverride(proto.overrides.script, "script");
        validOverride(proto.overrides.maleFid, "maleFid");
        validOverride(proto.overrides.femaleFid, "femaleFid");

        if (proto.overrides.inventoryFid && proto.type != FissionProtoType::Item) {
            addIssue(issues, field + ".overrides.inventoryFid", "Inventory artwork can only be overridden for items");
        }
        if (proto.overrides.aiPacket && proto.type != FissionProtoType::Critter) {
            addIssue(issues, field + ".overrides.aiPacket", "Combat AI can only be overridden for critters");
        }
        if ((proto.overrides.maleFid || proto.overrides.femaleFid) && proto.type != FissionProtoType::Item) {
            addIssue(issues, field + ".overrides.armorFid", "Male and female armor artwork can only be overridden for items");
        }
        if (proto.overrides.script && proto.type == FissionProtoType::Misc) {
            addIssue(issues, field + ".overrides.script", "FISSION does not apply script overrides to miscellaneous prototypes");
        }
    }

    for (std::size_t index = 0; index < typeCounts.size(); ++index) {
        if (typeCounts[index] > 500) {
            addIssue(issues, "prototypes", "FISSION supports at most 500 prototypes of each type because each prototype uses two message IDs");
        }
    }
    return issues;
}

std::optional<FissionProtoProjectFiles> serializeFissionProtoProject(
    const ProjectDescriptor& descriptor,
    const FissionProtoProject& protoProject,
    std::string* error)
{
    const auto issues = validateFissionProtoProject(descriptor, protoProject);
    if (!issues.empty()) {
        setError(error, issues.front().field + ": " + issues.front().message);
        return std::nullopt;
    }

    FissionProtoProjectFiles result;
    result.files.reserve(kProtoTypes.size() * 2);
    for (const ProtoTypeInfo& info : kProtoTypes) {
        const auto listPath = fissionProtoListRelativePath(descriptor.internalName, info.type);
        const auto messagePath = fissionProtoMessagesRelativePath(descriptor.internalName, info.type);
        if (!listPath || !messagePath) {
            setError(error, "Could not determine a FISSION prototype output path");
            return std::nullopt;
        }
        result.files.push_back({ *listPath, serializeList(protoProject, info.type) });
        result.files.push_back({ *messagePath, serializeMessages(protoProject, info.type) });
    }

    if (error != nullptr) {
        error->clear();
    }
    return result;
}

} // namespace geck::project
