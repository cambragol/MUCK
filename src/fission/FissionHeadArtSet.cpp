#include "FissionHeadArtSet.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <map>
#include <set>
#include <string>
#include <system_error>

namespace geck::fission {
namespace {

// These four files form the standard reaction presentation. Phoneme FRMs
// are an optional all-or-none capability for heads without voiced dialogue.
constexpr std::array<std::string_view, 4> kRequiredSuffixes = {
    "gn", "ng", "nb", "bn"
};
constexpr std::array<std::string_view, 3> kPhonemeSuffixes = {
    "gp", "np", "bp"
};

// FISSION knows all twelve animation slots, but gv/bv are optional extreme
// reaction transitions and fidget frame zero is only the zero-count fallback.
constexpr std::array<std::string_view, 12> kKnownSuffixes = {
    "gv", "gf0", "gn", "ng", "nf0", "nb", "bn", "bf0", "bv", "gp", "np", "bp"
};

char asciiLower(char value)
{
    const unsigned char ch = static_cast<unsigned char>(value);
    return ch >= 'A' && ch <= 'Z' ? static_cast<char>(ch + ('a' - 'A')) : value;
}

std::string lowerAscii(std::string_view value)
{
    std::string result;
    result.reserve(value.size());
    for (char ch : value) result.push_back(asciiLower(ch));
    return result;
}

bool endsWithIgnoreCase(std::string_view value, std::string_view suffix)
{
    if (value.size() < suffix.size()) return false;
    return lowerAscii(value.substr(value.size() - suffix.size())) == suffix;
}

bool validHeadBaseName(std::string_view name)
{
    if (name.empty() || name.size() > 31) return false;
    return std::all_of(name.begin(), name.end(), [](unsigned char ch) {
        return (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z')
            || (ch >= '0' && ch <= '9') || ch == '_';
    });
}

int fidgetNumber(const std::map<std::string, std::filesystem::path>& suffixPaths,
    std::string_view family, int number)
{
    const auto found = suffixPaths.find(lowerAscii(std::string(family) + std::to_string(number)));
    return found == suffixPaths.end() ? 0 : 1;
}

int contiguousFidgetCount(const std::map<std::string, std::filesystem::path>& suffixPaths,
    std::string_view family, std::vector<std::string>& missing)
{
    int count = 0;
    bool gap = false;
    for (int number = 1; number <= 3; ++number) {
        const std::string suffix = std::string(family) + std::to_string(number);
        const bool present = fidgetNumber(suffixPaths, family, number) != 0;
        if (present && !gap) {
            ++count;
        } else if (!present) {
            const bool laterExists = std::any_of(suffixPaths.begin(), suffixPaths.end(),
                [&](const auto& item) {
                    if (!item.first.starts_with(family)) return false;
                    int parsed = 0;
                    const std::string_view digits(item.first.data() + family.size(), item.first.size() - family.size());
                    const auto result = std::from_chars(digits.data(), digits.data() + digits.size(), parsed);
                    return result.ec == std::errc{} && result.ptr == digits.data() + digits.size()
                        && parsed > number && parsed <= 3;
                });
            if (laterExists) {
                gap = true;
                missing.push_back(suffix);
            }
        }
    }
    return count;
}

int suffixOrder(std::string_view suffix)
{
    if (suffix == "gv") return 0;
    if (suffix.starts_with("gf")) return 100 + std::stoi(std::string(suffix.substr(2)));
    if (suffix == "gn") return 200;
    if (suffix == "ng") return 300;
    if (suffix.starts_with("nf")) return 400 + std::stoi(std::string(suffix.substr(2)));
    if (suffix == "nb") return 500;
    if (suffix == "bn") return 600;
    if (suffix.starts_with("bf")) return 700 + std::stoi(std::string(suffix.substr(2)));
    if (suffix == "bv") return 800;
    if (suffix == "gp") return 900;
    if (suffix == "np") return 1000;
    if (suffix == "bp") return 1100;
    return 1200;
}

} // namespace

std::optional<FissionHeadFrameName> parseFissionHeadFrameName(const std::filesystem::path& path)
{
    std::string extension = lowerAscii(path.extension().string());
    if (extension != ".frm") return std::nullopt;

    const std::string stem = path.stem().string();
    const std::string lowerStem = lowerAscii(stem);
    for (const std::string_view suffix : kKnownSuffixes) {
        if (lowerStem.size() <= suffix.size() || !endsWithIgnoreCase(lowerStem, suffix)) continue;
        const std::string base = stem.substr(0, stem.size() - suffix.size());
        if (!validHeadBaseName(base)) return std::nullopt;
        const bool fidget = suffix == "gf0" || suffix == "nf0" || suffix == "bf0";
        return FissionHeadFrameName{ base, std::string(suffix), fidget, 0 };
    }

    if (lowerStem.size() > 3) {
        std::size_t digitStart = lowerStem.size();
        while (digitStart > 0 && lowerStem[digitStart - 1] >= '0' && lowerStem[digitStart - 1] <= '9') {
            --digitStart;
        }
        if (digitStart < lowerStem.size() && digitStart >= 3) {
            const std::string_view family(lowerStem.data() + digitStart - 2, 2);
            if (family == "gf" || family == "nf" || family == "bf") {
                const std::string base = stem.substr(0, digitStart - 2);
                const std::string suffix = lowerStem.substr(digitStart - 2);
                const std::string_view numberText(suffix.data() + 2, suffix.size() - 2);
                int number = 0;
                const auto parsed = std::from_chars(numberText.data(), numberText.data() + numberText.size(), number);
                // FISSION constructs one unpadded decimal digit (f0..f7).
                // Reject aliases such as gf01: the engine will look for gf1.
                if (numberText.size() == 1 && validHeadBaseName(base) && parsed.ec == std::errc{}
                    && parsed.ptr == numberText.data() + numberText.size() && number >= 0 && number <= 7) {
                    return FissionHeadFrameName{ base, suffix, true, number };
                }
            }
        }
    }
    return std::nullopt;
}

FissionHeadArtSet collectFissionHeadArtSet(
    std::string_view assetName,
    const std::vector<std::filesystem::path>& availableFramePaths)
{
    FissionHeadArtSet result;
    result.assetName = std::string(assetName);
    if (!validHeadBaseName(assetName)) {
        result.missingRequiredSuffixes.assign(kRequiredSuffixes.begin(), kRequiredSuffixes.end());
        return result;
    }

    const std::string wantedBase = lowerAscii(assetName);
    std::map<std::string, std::filesystem::path> suffixPaths;
    for (const auto& path : availableFramePaths) {
        const auto parsed = parseFissionHeadFrameName(path);
        if (!parsed || lowerAscii(parsed->assetName) != wantedBase) continue;
        suffixPaths.try_emplace(lowerAscii(parsed->suffix), path);
    }

    for (const std::string_view suffix : kRequiredSuffixes) {
        if (!suffixPaths.contains(std::string(suffix))) {
            result.missingRequiredSuffixes.emplace_back(suffix);
        }
    }

    const std::size_t phonemeCount = static_cast<std::size_t>(std::count_if(
        kPhonemeSuffixes.begin(), kPhonemeSuffixes.end(), [&](std::string_view suffix) {
            return suffixPaths.contains(std::string(suffix));
        }));
    result.lipSyncAvailable = phonemeCount == kPhonemeSuffixes.size();
    if (phonemeCount != 0 && phonemeCount != kPhonemeSuffixes.size()) {
        for (const std::string_view suffix : kPhonemeSuffixes) {
            if (!suffixPaths.contains(std::string(suffix))) {
                result.missingRequiredSuffixes.emplace_back(suffix);
            }
        }
    }

    result.goodFidgetCount = contiguousFidgetCount(suffixPaths, "gf", result.missingFidgetSuffixes);
    result.neutralFidgetCount = contiguousFidgetCount(suffixPaths, "nf", result.missingFidgetSuffixes);
    result.badFidgetCount = contiguousFidgetCount(suffixPaths, "bf", result.missingFidgetSuffixes);

    // When a group has numbered fidgets, FISSION selects 1..count and never
    // needs its frame-zero file. With a zero count, however, _gdSetupFidget
    // builds that group's frame-zero FID as the fallback.
    if (result.goodFidgetCount == 0 && !suffixPaths.contains("gf0")) {
        result.missingRequiredSuffixes.emplace_back("gf0");
    }
    if (result.neutralFidgetCount == 0 && !suffixPaths.contains("nf0")) {
        result.missingRequiredSuffixes.emplace_back("nf0");
    }
    if (result.badFidgetCount == 0 && !suffixPaths.contains("bf0")) {
        result.missingRequiredSuffixes.emplace_back("bf0");
    }
    std::sort(result.missingRequiredSuffixes.begin(), result.missingRequiredSuffixes.end());

    for (const auto& [suffix, path] : suffixPaths) {
        result.framePaths.push_back(path);
        if ((suffix.starts_with("gf") || suffix.starts_with("nf") || suffix.starts_with("bf"))
            && suffix.size() > 2) {
            int number = 0;
            const std::string_view digits(suffix.data() + 2, suffix.size() - 2);
            const auto parsed = std::from_chars(digits.data(), digits.data() + digits.size(), number);
            if (parsed.ec == std::errc{} && parsed.ptr == digits.data() + digits.size()
                && number > 3) {
                result.extraFidgetSuffixes.push_back(suffix);
            }
        }
    }
    std::sort(result.framePaths.begin(), result.framePaths.end(), [](const auto& left, const auto& right) {
        const auto leftName = parseFissionHeadFrameName(left);
        const auto rightName = parseFissionHeadFrameName(right);
        const int leftOrder = leftName ? suffixOrder(leftName->suffix) : 1200;
        const int rightOrder = rightName ? suffixOrder(rightName->suffix) : 1200;
        return leftOrder == rightOrder
            ? lowerAscii(left.generic_string()) < lowerAscii(right.generic_string())
            : leftOrder < rightOrder;
    });
    std::sort(result.extraFidgetSuffixes.begin(), result.extraFidgetSuffixes.end());
    return result;
}

std::vector<std::string> discoverFissionHeadArtSetNames(
    const std::vector<std::filesystem::path>& availableFramePaths)
{
    std::map<std::string, std::string> names;
    for (const auto& path : availableFramePaths) {
        const auto parsed = parseFissionHeadFrameName(path);
        if (!parsed) continue;
        names.try_emplace(lowerAscii(parsed->assetName), parsed->assetName);
    }
    std::vector<std::string> result;
    result.reserve(names.size());
    for (auto& [key, name] : names) {
        (void)key;
        result.push_back(std::move(name));
    }
    return result;
}

} // namespace geck::fission
