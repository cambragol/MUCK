#include "project/ProjectDescriptor.h"

#include <array>
#include <cctype>
#include <random>
#include <string>

namespace geck::project {
namespace {

bool hasNonWhitespace(std::string_view value) noexcept
{
    for (unsigned char c : value) {
        if (!std::isspace(c)) {
            return true;
        }
    }
    return false;
}

bool equalsIgnoreCaseAscii(std::string_view left, std::string_view right) noexcept
{
    if (left.size() != right.size()) {
        return false;
    }
    for (std::size_t i = 0; i < left.size(); ++i) {
        unsigned char a = static_cast<unsigned char>(left[i]);
        unsigned char b = static_cast<unsigned char>(right[i]);
        if (a >= 'A' && a <= 'Z') {
            a = static_cast<unsigned char>(a + ('a' - 'A'));
        }
        if (b >= 'A' && b <= 'Z') {
            b = static_cast<unsigned char>(b + ('a' - 'A'));
        }
        if (a != b) {
            return false;
        }
    }
    return true;
}

} // namespace

std::string generateProjectId()
{
    std::array<unsigned char, 16> bytes{};
    std::random_device random;
    for (unsigned char& byte : bytes) {
        byte = static_cast<unsigned char>(random());
    }

    // RFC 4122 UUID v4 version and variant bits.
    bytes[6] = static_cast<unsigned char>((bytes[6] & 0x0F) | 0x40);
    bytes[8] = static_cast<unsigned char>((bytes[8] & 0x3F) | 0x80);

    constexpr char hex[] = "0123456789abcdef";
    std::string result;
    result.reserve(36);
    for (std::size_t i = 0; i < bytes.size(); ++i) {
        if (i == 4 || i == 6 || i == 8 || i == 10) {
            result.push_back('-');
        }
        result.push_back(hex[(bytes[i] >> 4) & 0x0F]);
        result.push_back(hex[bytes[i] & 0x0F]);
    }
    return result;
}

bool isValidProjectId(std::string_view value) noexcept
{
    if (value.size() != 36) {
        return false;
    }

    for (std::size_t i = 0; i < value.size(); ++i) {
        if (i == 8 || i == 13 || i == 18 || i == 23) {
            if (value[i] != '-') {
                return false;
            }
        } else if (!std::isxdigit(static_cast<unsigned char>(value[i]))) {
            return false;
        }
    }
    return true;
}

bool isValidInternalName(std::string_view value) noexcept
{
    if (value.empty() || value.size() > kMaximumInternalNameLength) {
        return false;
    }

    for (unsigned char c : value) {
        const bool allowed = (c >= 'a' && c <= 'z')
            || (c >= 'A' && c <= 'Z')
            || (c >= '0' && c <= '9')
            || c == '_';
        if (!allowed) {
            return false;
        }
    }
    return true;
}

bool isValidFissionModName(std::string_view value) noexcept
{
    return value.size() <= kMaximumFissionDependencyNameLength && isValidInternalName(value);
}

std::vector<DescriptorIssue> validateProjectDescriptor(const ProjectDescriptor& descriptor)
{
    std::vector<DescriptorIssue> issues;

    if (descriptor.schemaVersion != kCurrentProjectSchemaVersion) {
        issues.push_back({
            DescriptorIssueCode::UnsupportedSchemaVersion,
            "schemaVersion",
            "Unsupported project descriptor schema version",
        });
    }
    if (!isValidProjectId(descriptor.projectId)) {
        issues.push_back({
            DescriptorIssueCode::InvalidProjectId,
            "projectId",
            "Project ID must be a canonical UUID",
        });
    }
    if (!hasNonWhitespace(descriptor.displayName)) {
        issues.push_back({
            DescriptorIssueCode::EmptyDisplayName,
            "displayName",
            "Project display name cannot be empty",
        });
    }
    if (!isValidInternalName(descriptor.internalName)) {
        issues.push_back({
            DescriptorIssueCode::InvalidInternalName,
            "internalName",
            "Internal name must contain 1-64 ASCII letters, digits or underscores",
        });
    }
    if (!hasNonWhitespace(descriptor.version)) {
        issues.push_back({
            DescriptorIssueCode::EmptyVersion,
            "version",
            "Project version cannot be empty",
        });
    }
    const TargetProfile* target = findTargetProfile(descriptor.target);
    if (target == nullptr) {
        issues.push_back({
            DescriptorIssueCode::UnsupportedTarget,
            "target",
            "Project target profile is not supported by this MUCK version",
        });
    }

    if (!descriptor.dependencies.empty()) {
        if (target == nullptr || !target->supportsIndependentMods) {
            issues.push_back({
                DescriptorIssueCode::InvalidDependencies,
                "dependencies",
                "FISSION mod dependencies are only supported by FISSION project targets",
            });
        }
        if (descriptor.dependencies.size() > kMaximumFissionDependencies) {
            issues.push_back({
                DescriptorIssueCode::InvalidDependencies,
                "dependencies",
                "FISSION supports at most 16 mod dependencies",
            });
        }
        for (std::size_t i = 0; i < descriptor.dependencies.size(); ++i) {
            const std::string& dependency = descriptor.dependencies[i];
            if (!isValidFissionModName(dependency)) {
                issues.push_back({
                    DescriptorIssueCode::InvalidDependencies,
                    "dependencies[" + std::to_string(i) + "]",
                    "Dependency names must contain 1-63 ASCII letters, digits or underscores",
                });
                continue;
            }
            if (equalsIgnoreCaseAscii(dependency, descriptor.internalName)) {
                issues.push_back({
                    DescriptorIssueCode::InvalidDependencies,
                    "dependencies[" + std::to_string(i) + "]",
                    "A project cannot depend on itself",
                });
            }
            for (std::size_t previous = 0; previous < i; ++previous) {
                if (equalsIgnoreCaseAscii(dependency, descriptor.dependencies[previous])) {
                    issues.push_back({
                        DescriptorIssueCode::InvalidDependencies,
                        "dependencies[" + std::to_string(i) + "]",
                        "Dependency names must be unique (case-insensitive)",
                    });
                    break;
                }
            }
        }
    }

    return issues;
}

} // namespace geck::project
