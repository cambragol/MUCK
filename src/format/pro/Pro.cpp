#include "Pro.h"
#include <cstring>

namespace geck {

Pro::Pro(std::filesystem::path path)
    : IFile(path) {
    initializeDataStructures();
}

void Pro::initializeDataStructures() {
    memset(&header, 0, sizeof(header));
    memset(&commonItemData, 0, sizeof(commonItemData));
    memset(&armorData, 0, sizeof(armorData));
    memset(&containerData, 0, sizeof(containerData));
    memset(&drugData, 0, sizeof(drugData));
    memset(&weaponData, 0, sizeof(weaponData));
    memset(&ammoData, 0, sizeof(ammoData));
    memset(&miscData, 0, sizeof(miscData));
    memset(&keyData, 0, sizeof(keyData));
    memset(&critterData, 0, sizeof(critterData));
    memset(&sceneryData, 0, sizeof(sceneryData));
    memset(&tileData, 0, sizeof(tileData));
    memset(&miscObjectData, 0, sizeof(miscObjectData));

    _objectSubtypeId = 0;
}

void Pro::initializeFissionItemDefaults(ITEM_TYPE itemType) {
    setObjectSubtypeId(static_cast<unsigned int>(itemType));

    // Match FISSION proto_item_init() for a newly-authored ITEM. The default FID
    // is buildFid(OBJ_TYPE_ITEM, 0, 0, 0, 0), the fallback art used by FISSION
    // when the prototype-number-derived item art is unavailable.
    header.FID = 0x01000000;
    header.light_distance = 0;
    header.light_intensity = 0;
    header.flags = static_cast<uint32_t>(ProtoFlags::FLAT)
        | static_cast<uint32_t>(ProtoFlags::LIGHT_THRU)
        | static_cast<uint32_t>(ProtoFlags::SHOOT_THRU);

    commonItemData.flagsExt = static_cast<uint32_t>(ExtendedItemFlags::LOOK)
        | static_cast<uint32_t>(ExtendedItemFlags::CAN_PICK_UP);
    commonItemData.SID = static_cast<uint32_t>(-1);
    commonItemData.materialId = 1;
    commonItemData.itemSize = 1;
    commonItemData.weight = 10;
    commonItemData.basePrice = 0;
    commonItemData.inventoryFID = -1;
    commonItemData.soundId = static_cast<uint8_t>('0');

    switch (itemType) {
        case ITEM_TYPE::ARMOR:
            armorData = {};
            armorData.perk = static_cast<uint32_t>(-1);
            armorData.armorMaleFID = -1;
            armorData.armorFemaleFID = -1;
            break;
        case ITEM_TYPE::CONTAINER:
            containerData = {};
            containerData.maxSize = 250;
            commonItemData.flagsExt |= static_cast<uint32_t>(ExtendedItemFlags::CAN_USE);
            break;
        case ITEM_TYPE::DRUG:
            drugData = {};
            drugData.stat0 = 0; // STAT_STRENGTH
            drugData.stat1 = static_cast<uint32_t>(-1);
            drugData.stat2 = static_cast<uint32_t>(-1);
            commonItemData.flagsExt |= static_cast<uint32_t>(ExtendedItemFlags::CAN_USE_ON);
            break;
        case ITEM_TYPE::WEAPON:
            weaponData = {};
            weaponData.projectilePID = -1;
            weaponData.criticalFailureType = 0;
            weaponData.perk = static_cast<uint32_t>(-1);
            weaponData.ammoPID = -1;
            break;
        case ITEM_TYPE::AMMO:
            ammoData = {};
            ammoData.quantity = 20;
            ammoData.damageMultiplier = 1;
            ammoData.damageDivisor = 1;
            break;
        case ITEM_TYPE::MISC:
            miscData = {};
            miscData.powerTypePid = -1;
            miscData.powerType = 20;
            break;
        case ITEM_TYPE::KEY:
            keyData = {};
            keyData.keyCode = -1;
            commonItemData.flagsExt |= static_cast<uint32_t>(ExtendedItemFlags::CAN_USE_ON);
            break;
    }
}

void Pro::initializeFissionCritterDefaults() {
    // Match FISSION proto_critter_init() and protoCritterDataResetStats(). Keep
    // the project-assigned PID and message ID intact.
    header.FID = 0x01000000; // buildFid(OBJ_TYPE_CRITTER, 0, 0, 0, 0) fallback.
    header.light_distance = 0;
    header.light_intensity = 0;
    header.flags = static_cast<uint32_t>(ProtoFlags::LIGHT_THRU);

    commonItemData.flagsExt = static_cast<uint32_t>(ExtendedItemFlags::LOOK)
        | static_cast<uint32_t>(ExtendedItemFlags::CAN_TALK_TO);
    commonItemData.SID = static_cast<uint32_t>(-1);

    critterData = {};
    critterData.headFID = static_cast<uint32_t>(-1);
    critterData.aiPacket = 1;
    critterData.teamNumber = 0;
    critterData.flags = 0;
    for (int i = 0; i < SPECIAL_STATS_COUNT; ++i) {
        critterData.specialStats[i] = 5;
    }
    // Derived-stat defaults are zero except EMP resistance (stat index 29).
    critterData.damageResist[5] = 100;
    critterData.age = 25;
    critterData.gender = 0;
    critterData.bodyType = 0;
    critterData.experienceForKill = 60;
    critterData.killType = 0;
    critterData.damageType = 0;
}

void Pro::initializeFissionSceneryDefaults(SCENERY_TYPE sceneryType) {
    // Match FISSION proto_scenery_init() and proto_scenery_subdata_init().
    // Project-assigned PID and message ID remain untouched. FID uses the
    // fallback scenery art (index zero); the user can choose a target FRM.
    setObjectSubtypeId(static_cast<unsigned int>(sceneryType));

    header.FID = 0x02000000;
    header.light_distance = 0;
    header.light_intensity = 0;
    header.flags = 0;

    commonItemData.flagsExt = static_cast<uint32_t>(ExtendedSceneryFlags::LOOK);
    commonItemData.SID = static_cast<uint32_t>(-1);

    sceneryData = {};
    sceneryData.materialId = static_cast<uint32_t>(-1);
    sceneryData.soundId = static_cast<uint8_t>('0');

    switch (sceneryType) {
        case SCENERY_TYPE::DOOR:
            sceneryData.doorData.openFlags = 0;
            commonItemData.flagsExt |= static_cast<uint32_t>(ExtendedSceneryFlags::CAN_USE);
            break;
        case SCENERY_TYPE::STAIRS:
            sceneryData.stairsData.destinationBuiltTile = static_cast<uint32_t>(-1);
            sceneryData.stairsData.destinationMap = static_cast<uint32_t>(-1);
            commonItemData.flagsExt |= static_cast<uint32_t>(ExtendedSceneryFlags::CAN_USE);
            break;
        case SCENERY_TYPE::ELEVATOR:
            sceneryData.elevatorData.type = static_cast<uint32_t>(-1);
            sceneryData.elevatorData.level = static_cast<uint32_t>(-1);
            commonItemData.flagsExt |= static_cast<uint32_t>(ExtendedSceneryFlags::CAN_USE);
            break;
        case SCENERY_TYPE::LADDER_UP:
        case SCENERY_TYPE::LADDER_DOWN:
            sceneryData.ladderData.destinationBuiltTile = static_cast<uint32_t>(-1);
            commonItemData.flagsExt |= static_cast<uint32_t>(ExtendedSceneryFlags::CAN_USE);
            break;
        case SCENERY_TYPE::GENERIC:
            sceneryData.genericData.genericFlags = 0;
            break;
    }
}

void Pro::initializeFissionWallDefaults() {
    // Match FISSION proto_wall_init(). A newly authored prototype uses the
    // first wall art as the fallback until the author selects a specific FID.
    header.FID = 0x03000000;
    header.light_distance = 0;
    header.light_intensity = 0;
    header.flags = 0;

    commonItemData.flagsExt = static_cast<uint32_t>(ExtendedWallFlags::LOOK);
    commonItemData.SID = static_cast<uint32_t>(-1);
    wallData.materialId = 1;
}

void Pro::initializeFissionTileDefaults() {
    // Match FISSION proto_tile_init() using its fallback tile art.
    header.FID = 0x04000000;
    header.light_distance = 0;
    header.light_intensity = 0;
    header.flags = 0;

    tileData.flags = 0;
    tileData.extendedFlags = static_cast<uint32_t>(ExtendedItemFlags::LOOK);
    tileData.SID = static_cast<uint32_t>(-1);
    tileData.materialId = 1;
}

void Pro::initializeFissionMiscDefaults() {
    // Match FISSION proto_misc_init() for a newly-authored top-level MISC
    // prototype. The project-assigned PID and message ID remain untouched.
    // FISSION falls back to MISC art index zero when the PID-derived art is
    // unavailable; use that deterministic fallback for a new project object.
    header.FID = 0x05000000;
    header.light_distance = 0;
    header.light_intensity = 0;
    header.flags = 0;
    miscObjectData.extendedFlags = 0;
}

unsigned int Pro::objectSubtypeId() const {
    return _objectSubtypeId;
}

void Pro::setObjectSubtypeId(unsigned int objectSubtypeId) {
    _objectSubtypeId = objectSubtypeId;
}

Pro::OBJECT_TYPE Pro::type() const {
    int32_t type = (header.PID & 0x0F000000) >> 24;
    return static_cast<Pro::OBJECT_TYPE>(type);
}

Pro::ITEM_TYPE Pro::itemType() const {
    if (type() == OBJECT_TYPE::ITEM) {
        return static_cast<Pro::ITEM_TYPE>(_objectSubtypeId);
    }
    return Pro::ITEM_TYPE::MISC;
}

uint32_t Pro::protoFlags() const {
    return type() == OBJECT_TYPE::TILE ? tileData.flags : header.flags;
}

const std::string Pro::typeToString() const {
    return typeToString(type());
}

std::string Pro::typeToString(OBJECT_TYPE type) {
    switch (type) {
        case OBJECT_TYPE::ITEM:
            return "Item";
        case OBJECT_TYPE::CRITTER:
            return "Critter";
        case OBJECT_TYPE::SCENERY:
            return "Scenery";
        case OBJECT_TYPE::WALL:
            return "Wall";
        case OBJECT_TYPE::TILE:
            return "Tile";
        case OBJECT_TYPE::MISC:
            return "Misc";
    }
    return "Unknown proto";
}

} // namespace geck
