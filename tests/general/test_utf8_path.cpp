#include "util/Utf8Path.h"

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <string>

TEST_CASE("UTF-8 path conversion preserves non-ASCII characters", "[util][path]")
{
    const std::string input = "mods/\xE6\x97\xA5\xE6\x9C\xAC\xE8\xAA\x9E/My Fallout Mod";
    const std::u8string expected = u8"mods/\u65E5\u672C\u8A9E/My Fallout Mod";

    const std::filesystem::path path = geck::util::pathFromUtf8(input);

    REQUIRE(path.u8string() == expected);
}
