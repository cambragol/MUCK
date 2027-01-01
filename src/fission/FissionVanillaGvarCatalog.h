#pragma once

#include <optional>
#include <string_view>

namespace geck::fission {

/// Returns the source-defined vanilla GVAR symbol when the mounted vault13.gam
/// has a count matching a known FISSION game_vars.h enum. Unknown target data
/// deliberately remains unnamed rather than receiving a guessed identity.
[[nodiscard]] std::optional<std::string_view> fissionVanillaGvarName(
    int index, int vanillaCount) noexcept;

} // namespace geck::fission
