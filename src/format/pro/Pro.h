#pragma once

#include <istream>
#include <filesystem>

#include "format/IFile.h"

namespace geck {

class Pro : public IFile {
private:
    unsigned int _objectSubtypeId;

public:
    Pro(std::filesystem::path path);

    void initializeDataStructures();

    enum class OBJECT_TYPE : uint32_t {
        ITEM = 0,
        CRITTER,
        SCENERY,
        WALL,
        TILE,
        MISC
    };

    enum class ITEM_TYPE : uint32_t {
        ARMOR = 0,
        CONTAINER,
        DRUG,
        WEAPON,
        AMMO,
        MISC,
        KEY
    };

    void initializeFissionItemDefaults(ITEM_TYPE itemType);
    void initializeFissionCritterDefaults();
    enum class SCENERY_TYPE : uint32_t {
        DOOR = 0,
        STAIRS = 1,
        ELEVATOR = 2,
        LADDER_UP = 3,
        LADDER_DOWN = 4,
        GENERIC = 5,
        // Compatibility aliases for older MUCK callers. FISSION names these
        // serialized subtype values LADDER_UP and LADDER_DOWN.
        LADDER_BOTTOM = LADDER_UP,
        LADDER_TOP = LADDER_DOWN,
    };

    void initializeFissionSceneryDefaults(SCENERY_TYPE sceneryType = SCENERY_TYPE::GENERIC);
    void initializeFissionWallDefaults();
    void initializeFissionTileDefaults();
    void initializeFissionMiscDefaults();

    // PRO file format constants
    static constexpr int SPECIAL_STATS_COUNT = 7;  // STR, PER, END, CHR, INT, AGL, LCK
    static constexpr int DAMAGE_TYPES_ARMOR = 7;   // Normal, Laser, Fire, Plasma, Electrical, EMP, Explosion
    static constexpr int DAMAGE_TYPES_CRITTER = 9; // Includes Radiation and Poison
    static constexpr int SKILLS_COUNT = 18;        // All Fallout 2 skills
    static constexpr int BONUS_DAMAGE_THRESHOLD_COUNT = 7;
    static constexpr int BONUS_DAMAGE_RESISTANCE_COUNT = 9;
    static constexpr int FIELD_SIZE_BYTES = 4;     // Standard 32-bit field size

    // Runtime/map-object flags retained for existing map and instance editing.
    // The FISSION prototype header has its own exact ProtoFlags enum below.
    enum class ObjectFlags : uint32_t {
        OBJECT_HIDDEN = 0x01,               // Object is hidden from view
        OBJECT_NO_SAVE = 0x04,              // Specifies that the object should not be saved to the savegame file
        OBJECT_FLAT = 0x08,                 // Flat object (no height)
        OBJECT_NO_BLOCK = 0x10,             // Does not block movement
        OBJECT_LIGHTING = 0x20,             // Has lighting
        OBJECT_NO_REMOVE = 0x400,           // Specifies that the object should not be removed (freed) from the game world
        OBJECT_MULTIHEX = 0x800,            // Occupies multiple hexes
        OBJECT_NO_HIGHLIGHT = 0x1000,       // Cannot be highlighted
        OBJECT_QUEUED = 0x2000,             // Set if there was/is any event for the object
        OBJECT_TRANS_RED = 0x4000,          // Red transparency
        OBJECT_TRANS_NONE = 0x8000,         // No transparency
        OBJECT_TRANS_WALL = 0x10000,        // Wall transparency
        OBJECT_TRANS_GLASS = 0x20000,       // Glass transparency
        OBJECT_TRANS_STEAM = 0x40000,       // Steam transparency
        OBJECT_TRANS_ENERGY = 0x80000,      // Energy transparency
        OBJECT_IN_LEFT_HAND = 0x1000000,    // In left hand
        OBJECT_IN_RIGHT_HAND = 0x2000000,   // In right hand
        OBJECT_WORN = 0x4000000,            // Being worn
        OBJECT_WALL_TRANS_END = 0x10000000, // Wall transparency end
        OBJECT_LIGHT_THRU = 0x20000000,     // Light passes through
        OBJECT_SEEN = 0x40000000,           // Has been seen
        OBJECT_SHOOT_THRU = 0x80000000,     // Can shoot through

        // Composite flags
        OBJECT_IN_ANY_HAND = OBJECT_IN_LEFT_HAND | OBJECT_IN_RIGHT_HAND,
        OBJECT_EQUIPPED = OBJECT_IN_ANY_HAND | OBJECT_WORN,
        OBJECT_OPEN_DOOR = OBJECT_SHOOT_THRU | OBJECT_LIGHT_THRU | OBJECT_NO_BLOCK,
    };

    // Header flags defined by FISSION's proto_types.h ProtoFlags enum.
    enum class ProtoFlags : uint32_t {
        FLAT = 0x00000008,
        NO_BLOCK = 0x00000010,
        MULTIHEX = 0x00000800,
        NO_HIGHLIGHT = 0x00001000,
        TRANS_RED = 0x00004000,
        TRANS_NONE = 0x00008000,
        TRANS_WALL = 0x00010000,
        TRANS_GLASS = 0x00020000,
        TRANS_STEAM = 0x00040000,
        TRANS_ENERGY = 0x00080000,
        WALL_TRANS_END = 0x10000000,
        LIGHT_THRU = 0x20000000,
        SHOOT_THRU = 0x80000000,
    };

    // Critter flags from FISSION obj_types.h.
    enum class CritterFlags : uint32_t {
        CRITTER_BARTER = 0x02,          // Can barter with
        CRITTER_NO_STEAL = 0x20,        // Cannot steal from
        CRITTER_NO_DROP = 0x40,         // Cannot drop items
        CRITTER_NO_LIMBS = 0x80,        // No limb damage
        CRITTER_NO_AGE = 0x100,         // Does not age
        CRITTER_NO_HEAL = 0x200,        // Cannot heal
        CRITTER_INVULNERABLE = 0x400,   // Cannot be damaged
        CRITTER_FLAT = 0x800,           // Cannot be flattened on death.
        CRITTER_NO_FLATTEN = CRITTER_FLAT, // Compatibility alias for existing MUCK callers.
        CRITTER_SPECIAL_DEATH = 0x1000, // Special death animation
        CRITTER_LONG_LIMBS = 0x2000,    // Has long limbs
        CRITTER_NO_KNOCKBACK = 0x4000,  // Cannot be knocked back
    };

    // FISSION item extended flags. The low byte stores the two attack-mode nibbles.
    enum class ExtendedItemFlags : uint32_t {
        // A weapon's attack modes, packed in the low byte of the extended flags (not header.flags):
        // FISSION item.cc weaponGetAttackTypeForHitMode reads the primary mode as
        // extendedFlags & 0x0F and the secondary as (extendedFlags & 0xF0) >> 4, each an index into
        // the engine's _attack_subtype / _attack_anim / _attack_skill tables.
        ANIMATION_PRIMARY_MASK = 0x0000000F,
        ANIMATION_SECONDARY_MASK = 0x000000F0,

        BIG_GUN = 0x00000100,
        TWO_HANDED = 0x00000200,
        // 0x00000400 is a sfall energy-weapon extension, not a FISSION-defined item flag.
        CAN_USE = 0x00000800,
        CAN_USE_ON = 0x00001000,
        LOOK = 0x00002000, // FISSION defines this bit but notes it is not checked.
        CAN_TALK_TO = 0x00004000,
        CAN_PICK_UP = 0x00008000,
        // Integral/natural items count toward weight and cannot be dropped.
        ITEM_HIDDEN = 0x08000000,
    };

    // Scenery-specific meanings in FISSION's shared extended-flags word.
    // Unknown bits remain editable through the raw hexadecimal field.
    enum class ExtendedSceneryFlags : uint32_t {
        MAGIC_HANDS_GROUND = 0x00000001,
        CAN_USE = 0x00000800,
        LOOK = 0x00002000,
        HIDDEN = 0x08000000,
        NORTH_CORNER = 0x10000000,
        SOUTH_CORNER = 0x20000000,
        EAST_CORNER = 0x40000000,
        WEST_CORNER = 0x80000000,
    };

    // Wall-specific meanings in FISSION's shared extended-flags word.
    // Corner bits influence wall visibility/occlusion; preserve the complete
    // word because FISSION also carries unknown or future extension bits.
    enum class ExtendedWallFlags : uint32_t {
        LOOK = 0x00002000,
        HIDDEN = 0x08000000,
        NORTH_CORNER = 0x10000000,
        SOUTH_CORNER = 0x20000000,
        EAST_CORNER = 0x40000000,
        WEST_CORNER = 0x80000000,
    };

    enum class GenericSceneryFlags : uint32_t {
        OPENABLE = 0x00000004,
    };

    // Door/container interaction state. These bits overload OBJECT_IN_RIGHT_HAND /
    // OBJECT_WORN above; for doors/containers the engine stores them in the
    // object's data flags, not the main flags word (proto_instance.cc objectLock).
    enum class InteractionFlags : uint32_t {
        LOCKED = 0x02000000,
        JAMMED = 0x04000000,
    };

    // Attack-mode accessors; `flags` is commonItemData.flagsExt.
    static constexpr uint32_t getAnimationPrimary(uint32_t flags) {
        return flags & static_cast<uint32_t>(ExtendedItemFlags::ANIMATION_PRIMARY_MASK);
    }

    static constexpr uint32_t getAnimationSecondary(uint32_t flags) {
        return (flags & static_cast<uint32_t>(ExtendedItemFlags::ANIMATION_SECONDARY_MASK)) >> 4;
    }

    static constexpr uint32_t setAnimationPrimary(uint32_t flags, uint32_t animation) {
        return (flags & ~static_cast<uint32_t>(ExtendedItemFlags::ANIMATION_PRIMARY_MASK)) | (animation & 0xF);
    }

    static constexpr uint32_t setAnimationSecondary(uint32_t flags, uint32_t animation) {
        return (flags & ~static_cast<uint32_t>(ExtendedItemFlags::ANIMATION_SECONDARY_MASK)) | ((animation & 0xF) << 4);
    }

    template <typename FlagEnum>
    static constexpr bool hasFlag(uint32_t flags, FlagEnum flag) {
        return (flags & static_cast<uint32_t>(flag)) != 0;
    }

    template <typename FlagEnum>
    static constexpr uint32_t setFlag(uint32_t flags, FlagEnum flag) {
        return flags | static_cast<uint32_t>(flag);
    }

    template <typename FlagEnum>
    static constexpr uint32_t clearFlag(uint32_t flags, FlagEnum flag) {
        return flags & ~static_cast<uint32_t>(flag);
    }

    struct ProHeader {
        int32_t PID;
        uint32_t message_id;
        int32_t FID;
        uint32_t light_distance;
        uint32_t light_intensity;
        uint32_t flags;
    } header;

    // Native FISSION prototype data structures for different item types
    struct CommonItemData {
        uint32_t flagsExt;
        uint32_t SID;
        uint32_t materialId;
        uint32_t itemSize;
        uint32_t weight;
        uint32_t basePrice;
        int32_t inventoryFID;
        uint8_t soundId;
    } commonItemData;

    struct ArmorData {
        uint32_t armorClass;
        uint32_t damageResist[DAMAGE_TYPES_ARMOR]; // Normal, Laser, Fire, Plasma, Electrical, EMP, Explosion
        uint32_t damageThreshold[DAMAGE_TYPES_ARMOR];
        uint32_t perk;
        int32_t armorMaleFID;
        int32_t armorFemaleFID;
    } armorData;

    struct ContainerData {
        uint32_t maxSize;
        uint32_t openFlags; // FISSION container openFlags; bit 0 selects ground-level magic-hands animation.
    } containerData;

    struct DrugData {
        uint32_t stat0; // Stat ID for immediate effect (0-14)
        uint32_t stat1; // Stat ID for immediate effect (0-14)
        uint32_t stat2; // Stat ID for immediate effect (0-14)
        // instant effects
        int32_t amount0; // Modifier for stat0 (signed)
        int32_t amount1; // Modifier for stat1 (signed)
        int32_t amount2; // Modifier for stat2 (signed)
        // mid-delayed effects
        uint32_t duration1; // Delay before first effect (game minutes)
        int32_t amount0_1;  // First delayed effect for stat0
        int32_t amount1_1;  // First delayed effect for stat1
        int32_t amount2_1;  // First delayed effect for stat2
        // long-delayed effects
        uint32_t duration2;       // Delay before second effect (game minutes)
        int32_t amount0_2;        // Second delayed effect for stat0
        int32_t amount1_2;        // Second delayed effect for stat1
        int32_t amount2_2;        // Second delayed effect for stat2
        uint32_t addictionRate;   // Addiction chance (percentage)
        uint32_t addictionEffect; // Addiction perk ID
        uint32_t addictionOnset;  // Delay before addiction effect (game minutes)
    } drugData;

    struct WeaponData {
        uint32_t animationCode;
        uint32_t damageMin, damageMax;
        uint32_t damageType;
        uint32_t rangePrimary, rangeSecondary;
        int32_t projectilePID;
        uint32_t minimumStrength;
        uint32_t actionCostPrimary, actionCostSecondary;
        int32_t criticalFailureType;
        uint32_t perk;
        uint32_t burstRounds;
        uint32_t ammoType;
        int32_t ammoPID;
        uint32_t ammoCapacity;
        uint8_t soundId; // FISSION weapon record ends with this byte (122 bytes total).
    } weaponData;

    // FISSION ProtoItemAmmoData: ac_adjust, dr_adjust, dam_mult, and dam_div.
    struct AmmoData {
        uint32_t caliber;
        uint32_t quantity;
        int32_t armorClassModifier;       // AC modifier
        int32_t damageResistModifier; // DR modifier
        int32_t damageMultiplier;     // damage multiplier
        int32_t damageDivisor;        // FISSION dam_div
    } ammoData;

    // FISSION ProtoItemMiscData: power type PID, caliber/type, and charges.
    struct MiscData {
        int32_t powerTypePid; // the ammo proto that recharges it, or -1
        uint32_t powerType;   // the charge's caliber
        uint32_t charges;
    } miscData;

    struct KeyData {
        int32_t keyCode;
    } keyData;

    struct CritterData {
        uint32_t headFID; // FISSION stores this as int; uint32_t preserves the raw -1 sentinel.
        uint32_t aiPacket;
        uint32_t teamNumber;
        uint32_t flags;
        // FISSION STAT_STRENGTH through STAT_GENDER, in stat_defs.h order.
        int32_t specialStats[SPECIAL_STATS_COUNT];
        int32_t maxHitPoints;
        int32_t actionPoints;
        int32_t armorClass;
        int32_t unarmedDamage;
        int32_t meleeDamage;
        int32_t carryWeightMax;
        int32_t sequence;
        int32_t healingRate;
        int32_t criticalChance;
        int32_t betterCriticals;
        int32_t damageThreshold[DAMAGE_TYPES_ARMOR];
        int32_t damageResist[DAMAGE_TYPES_CRITTER];
        int32_t age;
        int32_t gender;
        // FISSION's bonusStats[35], exactly matching the base stat order.
        int32_t bonusSpecialStats[SPECIAL_STATS_COUNT];
        int32_t bonusHealthPoints;
        int32_t bonusActionPoints;
        int32_t bonusArmorClass;
        int32_t bonusUnarmedDamage;
        int32_t bonusMeleeDamage;
        int32_t bonusCarryWeight;
        int32_t bonusSequence;
        int32_t bonusHealingRate;
        int32_t bonusCriticalChance;
        int32_t bonusBetterCriticals;
        int32_t bonusDamageThreshold[BONUS_DAMAGE_THRESHOLD_COUNT];
        int32_t bonusDamageResistance[BONUS_DAMAGE_RESISTANCE_COUNT];
        int32_t bonusAge;
        int32_t bonusGender;
        int32_t skills[SKILLS_COUNT];
        int32_t bodyType;
        int32_t experienceForKill;
        int32_t killType;
        int32_t damageType; // Optional in 412-byte legacy CRITTER records.
    } critterData;

    struct SceneryData {
        uint32_t materialId;
        uint8_t soundId;
        // FISSION SceneryProtoDoorData.
        struct {
            uint32_t openFlags;
            uint32_t keyCode;
        } doorData;
        // FISSION SceneryProtoStairsData.
        struct {
            uint32_t destinationBuiltTile;
            uint32_t destinationMap;
        } stairsData;
        // FISSION SceneryProtoElevatorData.
        struct {
            uint32_t type;
            uint32_t level;
        } elevatorData;
        // FISSION SceneryProtoLadderData. The map destination is per-instance
        // map-object data, not part of the Scenery PRO record.
        struct {
            uint32_t destinationBuiltTile;
        } ladderData;
        // FISSION SceneryProtoGenericData.
        struct {
            uint32_t genericFlags;
        } genericData;
    } sceneryData;

    struct WallData {
        uint32_t materialId;
    } wallData;

    struct TileData {
        uint32_t flags;
        uint32_t extendedFlags;
        uint32_t SID;
        uint32_t materialId;
    } tileData;

    // FISSION MiscProto has the common six-word header followed by one
    // type-specific 32-bit extendedFlags word. This is distinct from the
    // ITEM subtype MiscData above and from commonItemData used by other types.
    struct MiscObjectData {
        uint32_t extendedFlags;
    } miscObjectData;

    unsigned int objectSubtypeId() const;
    void setObjectSubtypeId(unsigned int objectSubtypeId);

    OBJECT_TYPE type() const;
    ITEM_TYPE itemType() const;
    [[nodiscard]] uint32_t protoFlags() const;

    const std::string typeToString() const;
    /// Canonical category name for an object type ("Item", "Critter", "Scenery", ...). The
    /// instance overload forwards to this, so callers holding only a type (e.g. decoded from a
    /// PID's high byte) reuse the same mapping instead of duplicating it.
    static std::string typeToString(OBJECT_TYPE type);

    /// A proto PID packs the object type in the high byte and the proto id in the low 24 bits.
    /// These are the one place that bit layout lives, so callers don't re-derive `>> 24` / `<< 24`.
    static OBJECT_TYPE typeOfPid(uint32_t pid) { return static_cast<OBJECT_TYPE>((pid >> 24) & 0xFFu); }
    static uint32_t makePid(OBJECT_TYPE type, uint32_t id) {
        return (static_cast<uint32_t>(type) << 24) | (id & 0x00FFFFFFu);
    }

    // Allow updating the file path for save operations
    void setPath(const std::filesystem::path& newPath) {
        _path = newPath;
        _filename = newPath.filename().string();
    }
};

} // namespace geck
