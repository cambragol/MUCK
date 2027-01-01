#include "ProReader.h"

#include <spdlog/spdlog.h>
#include <type_traits>

#include "format/pro/Pro.h"
#include "format/pro/ProHeaderFields.h"
#include "reader/ErrorMessages.h"

namespace geck {

/**
 * NOTE: All fields in PRO files are stored in big-endian format
 */
std::unique_ptr<Pro> ProReader::read() {
    try {
        FormatValidator::validateProFile(getBinaryUtils(), _path);

        auto& utils = getBinaryUtils();

        auto pro = std::make_unique<Pro>(_path);

        // Common header (layout shared with ProWriter via the visitor). Each field
        // is a big-endian 32-bit word; its own type decides the interpretation.
        visitProHeaderFields(*pro, [&utils](auto& field) {
            field = static_cast<std::remove_reference_t<decltype(field)>>(utils.readBE32());
        });

        switch (pro->type()) {
            case Pro::OBJECT_TYPE::TILE:
            case Pro::OBJECT_TYPE::MISC:
                break;
            default:
                pro->commonItemData.flagsExt = utils.readBE32();
                break;
        }

        switch (pro->type()) {
            case Pro::OBJECT_TYPE::ITEM:
            case Pro::OBJECT_TYPE::CRITTER:
            case Pro::OBJECT_TYPE::SCENERY:
            case Pro::OBJECT_TYPE::WALL:
                pro->commonItemData.SID = utils.readBE32();
                break;
            case Pro::OBJECT_TYPE::TILE:
            case Pro::OBJECT_TYPE::MISC:
                break;
        }

        switch (pro->type()) {
            case Pro::OBJECT_TYPE::ITEM: {
                uint32_t subtypeId = utils.readBE32();
                pro->setObjectSubtypeId(subtypeId);

                pro->commonItemData.materialId = utils.readBE32();
                pro->commonItemData.itemSize = utils.readBE32();
                pro->commonItemData.weight = utils.readBE32();
                pro->commonItemData.basePrice = utils.readBE32();
                pro->commonItemData.inventoryFID = utils.readBE32Signed();
                pro->commonItemData.soundId = utils.readU8();

                switch ((Pro::ITEM_TYPE)subtypeId) {
                    case Pro::ITEM_TYPE::ARMOR: {
                        pro->armorData.armorClass = utils.readBE32();
                        for (int i = 0; i < Pro::DAMAGE_TYPES_ARMOR; ++i) {
                            pro->armorData.damageResist[i] = utils.readBE32();
                        }
                        for (int i = 0; i < Pro::DAMAGE_TYPES_ARMOR; ++i) {
                            pro->armorData.damageThreshold[i] = utils.readBE32();
                        }
                        pro->armorData.perk = utils.readBE32();
                        pro->armorData.armorMaleFID = utils.readBE32Signed();
                        pro->armorData.armorFemaleFID = utils.readBE32Signed();
                        break;
                    }
                    case Pro::ITEM_TYPE::CONTAINER: {
                        pro->containerData.maxSize = utils.readBE32();
                        pro->containerData.openFlags = utils.readBE32();
                        break;
                    }
                    case Pro::ITEM_TYPE::DRUG: {
                        // Immediate effect stats (which stats to modify)
                        pro->drugData.stat0 = utils.readBE32();
                        pro->drugData.stat1 = utils.readBE32();
                        pro->drugData.stat2 = utils.readBE32();
                        // Immediate effect amounts (how much to modify)
                        pro->drugData.amount0 = utils.readBE32Signed();
                        pro->drugData.amount1 = utils.readBE32Signed();
                        pro->drugData.amount2 = utils.readBE32Signed();
                        // First delayed effect
                        pro->drugData.duration1 = utils.readBE32();
                        pro->drugData.amount0_1 = utils.readBE32Signed();
                        pro->drugData.amount1_1 = utils.readBE32Signed();
                        pro->drugData.amount2_1 = utils.readBE32Signed();
                        // Second delayed effect
                        pro->drugData.duration2 = utils.readBE32();
                        pro->drugData.amount0_2 = utils.readBE32Signed();
                        pro->drugData.amount1_2 = utils.readBE32Signed();
                        pro->drugData.amount2_2 = utils.readBE32Signed();
                        // Addiction data
                        pro->drugData.addictionRate = utils.readBE32();
                        pro->drugData.addictionEffect = utils.readBE32();
                        pro->drugData.addictionOnset = utils.readBE32();
                        break;
                    }
                    case Pro::ITEM_TYPE::WEAPON: {
                        pro->weaponData.animationCode = utils.readBE32();
                        // Follow FISSION's protoItemDataRead order: minimum, then maximum damage.
                        pro->weaponData.damageMin = utils.readBE32();
                        pro->weaponData.damageMax = utils.readBE32();
                        pro->weaponData.damageType = utils.readBE32();
                        pro->weaponData.rangePrimary = utils.readBE32();
                        pro->weaponData.rangeSecondary = utils.readBE32();
                        pro->weaponData.projectilePID = utils.readBE32Signed();
                        pro->weaponData.minimumStrength = utils.readBE32();
                        pro->weaponData.actionCostPrimary = utils.readBE32();
                        pro->weaponData.actionCostSecondary = utils.readBE32();
                        pro->weaponData.criticalFailureType = utils.readBE32Signed();
                        pro->weaponData.perk = utils.readBE32();
                        pro->weaponData.burstRounds = utils.readBE32();
                        pro->weaponData.ammoType = utils.readBE32();
                        pro->weaponData.ammoPID = utils.readBE32Signed();
                        pro->weaponData.ammoCapacity = utils.readBE32();
                        pro->weaponData.soundId = utils.readU8();

                        break;
                    }
                    case Pro::ITEM_TYPE::AMMO: {
                        pro->ammoData.caliber = utils.readBE32();
                        pro->ammoData.quantity = utils.readBE32();
                        pro->ammoData.armorClassModifier = utils.readBE32Signed();
                        pro->ammoData.damageResistModifier = utils.readBE32Signed();
                        pro->ammoData.damageMultiplier = utils.readBE32Signed();
                        pro->ammoData.damageDivisor = utils.readBE32Signed();
                        break;
                    }
                    case Pro::ITEM_TYPE::MISC: {
                        pro->miscData.powerTypePid = utils.readBE32Signed();
                        pro->miscData.powerType = utils.readBE32();
                        pro->miscData.charges = utils.readBE32();
                        break;
                    }
                    case Pro::ITEM_TYPE::KEY: {
                        pro->keyData.keyCode = utils.readBE32Signed();
                        break;
                    }
                }
                break;
            }
            case Pro::OBJECT_TYPE::CRITTER: {
                auto& critterData = pro->critterData;

                critterData.headFID = utils.readBE32();
                critterData.aiPacket = utils.readBE32();
                critterData.teamNumber = utils.readBE32();
                critterData.flags = utils.readBE32();

                // S P E C I A L stats (7 base stats)
                for (int i = 0; i < Pro::SPECIAL_STATS_COUNT; ++i) {
                    critterData.specialStats[i] = utils.readBE32Signed();
                }

                critterData.maxHitPoints = utils.readBE32Signed();
                critterData.actionPoints = utils.readBE32Signed();
                critterData.armorClass = utils.readBE32Signed();
                critterData.unarmedDamage = utils.readBE32Signed();
                critterData.meleeDamage = utils.readBE32Signed();
                critterData.carryWeightMax = utils.readBE32Signed();
                critterData.sequence = utils.readBE32Signed();
                critterData.healingRate = utils.readBE32Signed();
                critterData.criticalChance = utils.readBE32Signed();
                critterData.betterCriticals = utils.readBE32Signed();

                // Damage threshold (7 damage types)
                for (int i = 0; i < Pro::DAMAGE_TYPES_ARMOR; ++i) {
                    critterData.damageThreshold[i] = utils.readBE32Signed();
                }

                // Damage resist (9 damage types)
                for (int i = 0; i < Pro::DAMAGE_TYPES_CRITTER; ++i) {
                    critterData.damageResist[i] = utils.readBE32Signed();
                }

                critterData.age = utils.readBE32Signed();
                critterData.gender = utils.readBE32Signed();

                // Bonus SPECIAL stats (7 stats)
                for (int i = 0; i < Pro::SPECIAL_STATS_COUNT; ++i) {
                    critterData.bonusSpecialStats[i] = utils.readBE32Signed();
                }

                critterData.bonusHealthPoints = utils.readBE32Signed();
                critterData.bonusActionPoints = utils.readBE32Signed();
                critterData.bonusArmorClass = utils.readBE32Signed();
                critterData.bonusUnarmedDamage = utils.readBE32Signed();
                critterData.bonusMeleeDamage = utils.readBE32Signed();
                critterData.bonusCarryWeight = utils.readBE32Signed();
                critterData.bonusSequence = utils.readBE32Signed();
                critterData.bonusHealingRate = utils.readBE32Signed();
                critterData.bonusCriticalChance = utils.readBE32Signed();
                critterData.bonusBetterCriticals = utils.readBE32Signed();

                // Bonus damage threshold stats (7 values).
                for (int i = 0; i < Pro::BONUS_DAMAGE_THRESHOLD_COUNT; ++i) {
                    critterData.bonusDamageThreshold[i] = utils.readBE32Signed();
                }

                // Bonus damage resistance stats, including radiation and poison (9 values).
                for (int i = 0; i < Pro::BONUS_DAMAGE_RESISTANCE_COUNT; ++i) {
                    critterData.bonusDamageResistance[i] = utils.readBE32Signed();
                }

                critterData.bonusAge = utils.readBE32Signed();
                critterData.bonusGender = utils.readBE32Signed();

                // Skills (18 different skills)
                for (int i = 0; i < Pro::SKILLS_COUNT; ++i) {
                    critterData.skills[i] = utils.readBE32Signed();
                }

                critterData.bodyType = utils.readBE32Signed();
                critterData.experienceForKill = utils.readBE32Signed();
                critterData.killType = utils.readBE32Signed();

                // Damage type field is optional - certain maps (depolva, depolvb, kladwtwn) contains PRO files without it
                // Could be a remnant from Fallout 1 where the PRO format was 412 bytes vs 416 bytes in Fallout 2
                if (utils.bytesRemaining() >= Pro::FIELD_SIZE_BYTES) {
                    critterData.damageType = utils.readBE32Signed();
                } else {
                    critterData.damageType = 0; // Default value for 412-byte format
                    spdlog::debug("Critter PRO missing damage type field (412-byte format, likely Fallout 1 compatibility)");
                }

                break;
            }
            case Pro::OBJECT_TYPE::SCENERY: {
                uint32_t subtypeId = utils.readBE32();
                pro->setObjectSubtypeId(subtypeId);

                auto& sceneryData = pro->sceneryData;

                sceneryData.materialId = utils.readBE32();
                sceneryData.soundId = utils.readU8();

                switch ((Pro::SCENERY_TYPE)subtypeId) {
                    case Pro::SCENERY_TYPE::DOOR: {
                        sceneryData.doorData.openFlags = utils.readBE32();
                        sceneryData.doorData.keyCode = utils.readBE32();
                        break;
                    }
                    case Pro::SCENERY_TYPE::STAIRS: {
                        sceneryData.stairsData.destinationBuiltTile = utils.readBE32();
                        sceneryData.stairsData.destinationMap = utils.readBE32();
                        break;
                    }
                    case Pro::SCENERY_TYPE::ELEVATOR: {
                        sceneryData.elevatorData.type = utils.readBE32();
                        sceneryData.elevatorData.level = utils.readBE32();
                        break;
                    }
                    case Pro::SCENERY_TYPE::LADDER_UP:
                    case Pro::SCENERY_TYPE::LADDER_DOWN: {
                        sceneryData.ladderData.destinationBuiltTile = utils.readBE32();
                        break;
                    }
                    case Pro::SCENERY_TYPE::GENERIC: {
                        sceneryData.genericData.genericFlags = utils.readBE32();
                        break;
                    }
                }

                break;
            }
            case Pro::OBJECT_TYPE::WALL: {
                pro->wallData.materialId = utils.readBE32();
                break;
            }
            case Pro::OBJECT_TYPE::TILE: {
                pro->tileData.materialId = utils.readBE32();
                break;
            }
            case Pro::OBJECT_TYPE::MISC: {
                // MISC's only type-specific field is its extended flags. The common
                // prefix above skips flagsExt for MISC, so the proto's final field is
                // its extendedFlags (Fallout 2 CE reads exactly lightDistance/
                // lightIntensity/flags/extendedFlags for OBJ_TYPE_MISC). Preserve it
                // rather than discarding it, so a written MISC round-trips.
                pro->commonItemData.flagsExt = utils.readBE32();
                break;
            }
        }

        spdlog::debug("Successfully read PRO file: {} (type: {})", _path.string(), pro->typeToString());
        return pro;

    } catch (const FileReaderException&) {
        throw;
    } catch (const std::exception& e) {
        throw ParseException("Failed to parse PRO file: " + std::string(e.what()), _path);
    }
}

} // namespace geck
