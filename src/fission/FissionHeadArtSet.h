#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace geck::fission {

/// One component FRM in a FISSION talking-head animation set.
struct FissionHeadFrameName {
    std::string assetName;
    std::string suffix;
    bool fidget = false;
    int fidgetNumber = 0;
};

/// The FISSION files belonging to one heads.lst base-name entry.
/// The standard presentation requires gn/ng/nb/bn reaction transitions.
/// Phoneme FRMs gp/np/bp are an all-or-none capability: all three enable
/// lip-sync, while all three absent is valid for heads used without voiced
/// dialogue. A partial phoneme set is incomplete. The gv/bv extreme-reaction
/// transitions are optional. Frame-zero fidgets (gf0/nf0/bf0) are required
/// only when the corresponding numbered-fidget count is zero; otherwise
/// dialogue uses frames 1..3.
/// FISSION also recognizes numbered fidget FRMs 1..7; import preserves every
/// supported numbered component.
struct FissionHeadArtSet {
    std::string assetName;
    std::vector<std::filesystem::path> framePaths;
    std::vector<std::string> missingRequiredSuffixes;
    std::vector<std::string> missingFidgetSuffixes;
    std::vector<std::string> extraFidgetSuffixes;
    int goodFidgetCount = 0;
    int neutralFidgetCount = 0;
    int badFidgetCount = 0;
    bool lipSyncAvailable = false;

    [[nodiscard]] bool complete() const noexcept
    {
        return missingRequiredSuffixes.empty();
    }
};

/// Parse a FISSION talking-head component filename (or path), such as
/// vault_docgv.frm, vault_docgf1.frm, or vault_docbp.frm.
[[nodiscard]] std::optional<FissionHeadFrameName> parseFissionHeadFrameName(
    const std::filesystem::path& path);

/// Group available component FRMs for a base name. Missing mandatory base
/// animations make the set incomplete. Gaps in optional runtime fidgets 1..3
/// are reported separately; the count is limited to the consecutive prefix.
[[nodiscard]] FissionHeadArtSet collectFissionHeadArtSet(
    std::string_view assetName,
    const std::vector<std::filesystem::path>& availableFramePaths);

/// Discover candidate base names from a folder containing component FRMs.
/// This is used for the optional import-from-disk workflow, where no heads.lst
/// is available to provide the base-name catalogue.
[[nodiscard]] std::vector<std::string> discoverFissionHeadArtSetNames(
    const std::vector<std::filesystem::path>& availableFramePaths);

} // namespace geck::fission
