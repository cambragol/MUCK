#pragma once

#include <cstdint>
#include <string_view>

#include "format/pro/Pro.h"

namespace geck::fission {

inline constexpr uint32_t MOD_PROTO_START = 0x800000;
inline constexpr uint32_t MOD_PROTO_MAX = 0xFFFFFF;

uint32_t hashStringCi(std::string_view str);

uint32_t makeProtoPid(
    std::string_view modName,
    std::string_view protoName,
    Pro::OBJECT_TYPE type);

}