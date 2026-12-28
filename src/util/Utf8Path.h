#pragma once

#include <filesystem>
#include <string>
#include <string_view>

namespace geck::util {

inline std::filesystem::path pathFromUtf8(std::string_view value)
{
    std::u8string utf8;
    utf8.reserve(value.size());
    for (const char byte : value) {
        utf8.push_back(static_cast<char8_t>(static_cast<unsigned char>(byte)));
    }
    return std::filesystem::path(utf8);
}

} // namespace geck::util
