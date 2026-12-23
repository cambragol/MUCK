#include "FissionIds.h"

#include <cctype>
#include <stdexcept>
#include <string>

namespace geck::fission {

uint32_t hashStringCi(std::string_view str)
{
    uint32_t hash = 5381;

    for (unsigned char c : str) {
        c = static_cast<unsigned char>(std::tolower(c));
        hash = ((hash << 5) + hash) + c;
    }

    return hash;
}

uint32_t makeProtoPid(
    std::string_view modName,
    std::string_view protoName,
    Pro::OBJECT_TYPE type)
{
    if (modName.empty() || protoName.empty()) {
        throw std::invalid_argument("Mod and prototype names cannot be empty");
    }

    const uint32_t typeValue = static_cast<uint32_t>(type);

    if (typeValue > static_cast<uint32_t>(Pro::OBJECT_TYPE::MISC)) {
        throw std::invalid_argument("Invalid FISSION prototype type");
    }

    std::string key;
    key.reserve(modName.size() + protoName.size() + 1);
    key.append(modName);
    key.push_back(':');
    key.append(protoName);

    const uint32_t hash = hashStringCi(key);

    const uint32_t rangeSize = MOD_PROTO_MAX - MOD_PROTO_START + 1;
    const uint32_t index = MOD_PROTO_START + (hash % rangeSize);

    return (typeValue << 24) | index;
}

}