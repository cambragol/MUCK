#include "FissionProtoLoader.h"

#include "FissionIds.h"
#include "reader/pro/ProReader.h"
#include "resource/DataFileSystem.h"

#include <cstdint>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

namespace geck::fission {
namespace {

constexpr uint32_t kFidTypeMask = 0x0F000000u;
constexpr uint32_t kFidRotationMask = 0x70000000u;
constexpr uint32_t kFidAnimationMask = 0x00FF0000u;
constexpr uint32_t kFidWeaponMask = 0x0000F000u;

constexpr uint32_t kFidCritterType = 1;
constexpr uint32_t kFidInventoryType = 7;
constexpr uint32_t kRotationNorthEast = 0;
constexpr uint32_t kRotationEast = 1;
constexpr uint32_t kAnimationFallBack = 20;
constexpr uint32_t kAnimationFireDance = 33;
constexpr uint32_t kAnimationFallFrontBlood = 35;

std::string_view protoMessageBlockKey(Pro::OBJECT_TYPE type)
{
    switch (type) {
    case Pro::OBJECT_TYPE::ITEM:
        return "item";
    case Pro::OBJECT_TYPE::CRITTER:
        return "crit";
    case Pro::OBJECT_TYPE::SCENERY:
        return "scen";
    case Pro::OBJECT_TYPE::WALL:
        return "wall";
    case Pro::OBJECT_TYPE::TILE:
        return "tile";
    case Pro::OBJECT_TYPE::MISC:
        return "misc";
    }

    throw std::runtime_error("Invalid FISSION prototype type");
}

uint32_t buildFidInternal(int artIndex,
    uint32_t objectType,
    uint32_t animationType,
    uint32_t weaponCode,
    uint32_t rotation)
{
    // FISSION's buildFidInternal takes an unsigned short. Preserve that narrowing
    // conversion, including its behavior for negative or oversized list values.
    uint32_t frameId = static_cast<uint16_t>(artIndex);
    uint32_t extendedFlag = 0;

    if (frameId >= 4096 && frameId < 8192) {
        extendedFlag = 0x80000000u;
        frameId -= 4096;
    }

    return extendedFlag
        | ((rotation << 28) & kFidRotationMask)
        | ((objectType << 24) & kFidTypeMask)
        | ((animationType << 16) & kFidAnimationMask)
        | ((weaponCode << 12) & kFidWeaponMask)
        | (frameId & 0xFFFu);
}

uint32_t buildOverriddenFid(
    int artIndex,
    uint32_t originalFid,
    const FissionProtoLoadOptions& options)
{
    const uint32_t objectType = (originalFid & kFidTypeMask) >> 24;
    const uint32_t animationType = (originalFid & kFidAnimationMask) >> 16;
    const uint32_t weaponCode = (originalFid & kFidWeaponMask) >> 12;
    uint32_t rotation = (originalFid & kFidRotationMask) >> 28;

    // Match FISSION's buildFid(): only critter knockdown/death animations retain
    // a directional rotation. Other types/animations are forced to NE.
    if (objectType != kFidCritterType
        || animationType == kAnimationFireDance
        || animationType < kAnimationFallBack
        || animationType > kAnimationFallFrontBlood) {
        rotation = kRotationNorthEast;
    } else {
        if (!options.artExists) {
            throw std::runtime_error(
                "FISSION critter death-animation FID override requires an artExists callback");
        }

        if (!options.artExists(buildFidInternal(artIndex, objectType, animationType, weaponCode, rotation))) {
            rotation = rotation != kRotationEast
                    && options.artExists(buildFidInternal(
                        artIndex, objectType, animationType, weaponCode, kRotationEast))
                ? kRotationEast
                : kRotationNorthEast;
        }
    }

    return buildFidInternal(artIndex, objectType, animationType, weaponCode, rotation);
}

uint32_t buildInventoryFid(int artIndex)
{
    // FISSION uses buildFid(OBJ_TYPE_INVENTORY, index, 0, 0, 0). Inventory is
    // object type 7 and, as a non-critter type, always has NE rotation.
    return buildFidInternal(artIndex, kFidInventoryType, 0, 0, kRotationNorthEast);
}

void applyScriptOverride(Pro& proto, int scriptOverride)
{
    int scriptId = scriptOverride;
    if (scriptId > 0) {
        --scriptId; // FISSION list values are 1-based; PRO SIDs are 0-based.
    }

    switch (proto.type()) {
    case Pro::OBJECT_TYPE::ITEM:
    case Pro::OBJECT_TYPE::CRITTER:
    case Pro::OBJECT_TYPE::SCENERY:
    case Pro::OBJECT_TYPE::WALL:
        proto.commonItemData.SID = static_cast<uint32_t>(scriptId);
        break;
    case Pro::OBJECT_TYPE::TILE:
        // In MUCK's shared six-word PRO header, header.flags is the on-disk
        // slot that FISSION names tile.sid.
        proto.header.flags = static_cast<uint32_t>(scriptId);
        break;
    case Pro::OBJECT_TYPE::MISC:
        // FISSION deliberately ignores script overrides for MISC prototypes.
        break;
    }
}

} // namespace

void applyFissionProtoOverrides(
    Pro& proto,
    const FissionProtoOverrides& overrides,
    const FissionProtoLoadOptions& options)
{
    if (overrides.fid) {
        const uint32_t originalFid = static_cast<uint32_t>(proto.header.FID);
        proto.header.FID = static_cast<int32_t>(buildOverriddenFid(*overrides.fid, originalFid, options));
    }

    if (overrides.inventoryFid && proto.type() == Pro::OBJECT_TYPE::ITEM) {
        const int rawInventoryFid = *overrides.inventoryFid;
        const uint32_t inventoryFid = rawInventoryFid < 0x01000000
            ? buildInventoryFid(rawInventoryFid)
            : static_cast<uint32_t>(rawInventoryFid);
        proto.commonItemData.inventoryFID = static_cast<int32_t>(inventoryFid);
    }

    if (overrides.aiPacket && proto.type() == Pro::OBJECT_TYPE::CRITTER) {
        proto.critterData.aiPacket = static_cast<uint32_t>(*overrides.aiPacket);
    }

    if (overrides.script) {
        applyScriptOverride(proto, *overrides.script);
    }

    if (proto.type() == Pro::OBJECT_TYPE::ITEM && proto.itemType() == Pro::ITEM_TYPE::ARMOR) {
        if (overrides.maleFid) {
            proto.armorData.armorMaleFID = *overrides.maleFid;
        }
        if (overrides.femaleFid) {
            proto.armorData.armorFemaleFID = *overrides.femaleFid;
        }
    }
}

std::unique_ptr<Pro> loadFissionProto(
    const FissionProtoEntry& entry,
    const resource::DataFileSystem& files,
    const FissionProtoLoadOptions& options)
{
    if (entry.modName.empty() || entry.protoName.empty() || entry.protoPath.empty()) {
        throw std::invalid_argument("FISSION prototype registry entry is incomplete");
    }
    if (entry.messageOffset < 0) {
        throw std::invalid_argument("FISSION prototype message offset cannot be negative");
    }

    const auto bytes = files.readRawBytes(entry.protoPath);
    if (!bytes) {
        throw std::runtime_error("Could not read FISSION prototype: " + entry.protoPath.generic_string());
    }

    ProReader reader;
    std::unique_ptr<Pro> proto = reader.openFile(entry.protoPath, *bytes);
    if (!proto) {
        throw std::runtime_error("FISSION prototype reader returned no data: " + entry.protoPath.generic_string());
    }
    if (proto->type() != entry.type) {
        throw std::runtime_error(
            "FISSION prototype type does not match its registry list: " + entry.protoPath.generic_string());
    }

    // FISSION replaces the PID stored in the .pro with its generated runtime PID.
    proto->header.PID = static_cast<int32_t>(entry.pid);

    // Every prototype consumes two consecutive message IDs: name, then description.
    const uint32_t messageBase = makeMessageBlockBaseId(
        MessageBlockType::PROTO, entry.modName, protoMessageBlockKey(entry.type));
    proto->header.message_id = messageBase + (static_cast<uint32_t>(entry.messageOffset) * 2u);

    applyFissionProtoOverrides(*proto, entry.overrides, options);

    return proto;
}

} // namespace geck::fission
