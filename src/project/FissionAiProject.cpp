#include "project/FissionAiProject.h"

#include "fission/FissionIds.h"

#include <algorithm>
#include <array>
#include <cerrno>
#include <cctype>
#include <cstdlib>
#include <map>
#include <sstream>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace geck::project {
namespace {

constexpr std::array<std::string_view, 34> kRequiredNumericFields = {
    "max_dist", "min_to_hit", "min_hp", "aggression", "secondary_freq", "called_freq",
    "font", "color", "outline_color", "chance", "run_start", "run_end", "move_start",
    "move_end", "attack_start", "attack_end", "miss_start", "miss_end", "hit_head_start",
    "hit_head_end", "hit_left_arm_start", "hit_left_arm_end", "hit_right_arm_start",
    "hit_right_arm_end", "hit_torso_start", "hit_torso_end", "hit_right_leg_start",
    "hit_right_leg_end", "hit_left_leg_start", "hit_left_leg_end", "hit_eyes_start",
    "hit_eyes_end", "hit_groin_start", "hit_groin_end"
};

void setError(std::string* error, std::string message)
{
    if (error != nullptr) {
        *error = std::move(message);
    }
}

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

bool validPacketName(std::string_view value)
{
    if (value.empty() || value.size() > 63
        || value.front() == ' ' || value.back() == ' '
        || value.find_first_of("[];\r\n") != std::string_view::npos
        || value.find('\0') != std::string_view::npos) {
        return false;
    }
    return std::all_of(value.begin(), value.end(), [](unsigned char ch) {
        return ch >= 0x20 && ch <= 0x7e;
    });
}

bool validFieldKey(std::string_view key)
{
    if (key.empty() || key.size() > 40) {
        return false;
    }
    return std::all_of(key.begin(), key.end(), [](unsigned char ch) {
        return (ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') || ch == '_';
    });
}

bool validInteger(std::string_view value)
{
    if (value.empty()) {
        return false;
    }
    errno = 0;
    char* end = nullptr;
    const std::string copy(value);
    (void)std::strtol(copy.c_str(), &end, 0);
    return errno != ERANGE && end != copy.c_str() && end != nullptr && *end == '\0';
}

void addIssue(std::vector<FissionAiProjectIssue>& issues, std::string field, std::string message)
{
    issues.push_back({ std::move(field), std::move(message) });
}

std::string serializePacket(const FissionAiPacketDefinition& packet)
{
    std::ostringstream out;
    out << '[' << packet.name << "]\n";
    for (const auto& [key, value] : packet.fields) {
        // FISSION derives mod packet numbers from the file and section name.
        // A packet_num copied from a vanilla template is deliberately omitted.
        if (key == "packet_num") {
            continue;
        }
        out << key << '=' << value << '\n';
    }
    out << '\n';
    return out.str();
}

} // namespace

int fissionAiPacketNumber(std::string_view modName, std::string_view packetName) noexcept
{
    try {
        if (!isValidFissionModName(std::string(modName)) || packetName.empty()) {
            return -1;
        }
        return fission::makeCombatAiPacketNumber(modName, packetName);
    } catch (...) {
        return -1;
    }
}

std::optional<std::string> fissionAiProjectRelativePath(std::string_view modName)
{
    if (!isValidFissionModName(std::string(modName))) {
        return std::nullopt;
    }
    return "data/ai_" + std::string(modName) + ".txt";
}

std::vector<FissionAiProjectIssue> validateFissionAiProject(
    const ProjectDescriptor& descriptor,
    const FissionAiProject& aiProject)
{
    std::vector<FissionAiProjectIssue> issues;
    const auto descriptorIssues = validateProjectDescriptor(descriptor);
    if (!descriptorIssues.empty()) {
        for (const auto& issue : descriptorIssues) {
            addIssue(issues, issue.field, issue.message);
        }
        return issues;
    }

    const TargetProfile* profile = findTargetProfile(descriptor.target);
    if (profile == nullptr || !profile->supportsFissionRegistries) {
        addIssue(issues, "target", "Combat-AI authoring is only supported by FISSION project targets");
        return issues;
    }
    if (!isValidFissionModName(descriptor.internalName)) {
        addIssue(issues, "internalName", "FISSION mod names must contain 1-63 ASCII letters, digits or underscores");
    }
    if (aiProject.packets.size() > static_cast<std::size_t>(fission::MOD_PACKET_COUNT)) {
        addIssue(issues, "packets", "A FISSION mod cannot define more than 4096 combat-AI packets");
    }

    std::unordered_set<std::string> names;
    std::unordered_map<int, std::string> packetNumbers;
    for (std::size_t index = 0; index < aiProject.packets.size(); ++index) {
        const FissionAiPacketDefinition& packet = aiProject.packets[index];
        const std::string field = "packets[" + std::to_string(index) + "]";
        if (!validPacketName(packet.name)) {
            addIssue(issues, field + ".name", "AI packet names must be 1-63 printable ASCII characters without brackets or line breaks");
        } else {
            const std::string normalizedName = lowerAscii(packet.name);
            if (!names.emplace(normalizedName).second) {
                addIssue(issues, field + ".name", "AI packet names must be unique within the project, ignoring case");
            }
            const int packetNum = fissionAiPacketNumber(descriptor.internalName, packet.name);
            const auto [existing, inserted] = packetNumbers.emplace(packetNum, packet.name);
            if (!inserted && lowerAscii(existing->second) != normalizedName) {
                addIssue(issues, field + ".name",
                    "This name hashes to the same FISSION combat-AI packet number as '" + existing->second + "'");
            }
        }

        std::unordered_set<std::string> fieldNames;
        for (const auto& [key, value] : packet.fields) {
            if (!validFieldKey(key)) {
                addIssue(issues, field + ".fields", "AI field names must contain lowercase ASCII letters, digits or underscores");
            } else if (!fieldNames.emplace(lowerAscii(key)).second) {
                addIssue(issues, field + ".fields", "AI field names must be unique, ignoring case");
            }
            if (key == "packet_num") {
                addIssue(issues, field + ".fields.packet_num", "FISSION derives mod packet numbers from the mod file and section name");
            }
            if (value.size() > 255 || value.find_first_of(";\r\n") != std::string::npos
                || value.find('\0') != std::string::npos) {
                addIssue(issues, field + ".fields." + key, "AI field values must fit on one line, contain no semicolons and be no longer than 255 characters");
            }
        }

        for (const std::string_view required : kRequiredNumericFields) {
            const auto found = packet.fields.find(std::string(required));
            if (found == packet.fields.end()) {
                addIssue(issues, field + ".fields." + std::string(required),
                    "This required FISSION AI setting is missing. Create the packet from an existing AI template to retain all required settings.");
            } else if (!validInteger(found->second)) {
                addIssue(issues, field + ".fields." + std::string(required),
                    "This required FISSION AI setting must contain an integer value");
            }
        }
    }
    return issues;
}

std::optional<FissionAiProjectFiles> serializeFissionAiProject(
    const ProjectDescriptor& descriptor,
    const FissionAiProject& aiProject,
    std::string* error)
{
    const auto issues = validateFissionAiProject(descriptor, aiProject);
    if (!issues.empty()) {
        setError(error, issues.front().field + ": " + issues.front().message);
        return std::nullopt;
    }

    const auto relativePath = fissionAiProjectRelativePath(descriptor.internalName);
    if (!relativePath) {
        setError(error, "Could not determine the FISSION combat-AI output path");
        return std::nullopt;
    }

    std::ostringstream contents;
    for (const FissionAiPacketDefinition& packet : aiProject.packets) {
        contents << serializePacket(packet);
    }

    FissionAiProjectFiles result;
    result.files.push_back({ *relativePath, contents.str() });
    if (error != nullptr) {
        error->clear();
    }
    return result;
}

} // namespace geck::project
