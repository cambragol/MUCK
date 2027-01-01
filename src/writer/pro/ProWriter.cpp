#include "ProWriter.h"

#include <spdlog/spdlog.h>
#include "format/pro/ProHeaderFields.h"
#include "writer/WriterExceptions.h"

namespace geck {

bool ProWriter::write(const Pro& pro) {
    try {
        spdlog::debug("Writing PRO file: {}", getPath().string());

        auto& utils = getBinaryUtils();

        writeHeader(pro);

        // Common header prefix (flagsExt then SID), present for every type except
        // TILE/MISC. This mirrors ProReader; it used to be scattered into
        // writeItemData/writeWallData and was MISSING from writeCritterData/
        // writeSceneryData, which truncated those prototypes by 8 bytes.
        switch (pro.type()) {
            case Pro::OBJECT_TYPE::TILE:
            case Pro::OBJECT_TYPE::MISC:
                break;
            default:
                utils.writeBE32(pro.commonItemData.flagsExt);
                break;
        }
        switch (pro.type()) {
            case Pro::OBJECT_TYPE::ITEM:
            case Pro::OBJECT_TYPE::CRITTER:
            case Pro::OBJECT_TYPE::SCENERY:
            case Pro::OBJECT_TYPE::WALL:
                utils.writeBE32(pro.commonItemData.SID);
                break;
            default:
                break;
        }

        switch (pro.type()) {
            case Pro::OBJECT_TYPE::ITEM:
                writeItemData(pro);
                break;
            case Pro::OBJECT_TYPE::CRITTER:
                writeCritterData(pro);
                break;
            case Pro::OBJECT_TYPE::SCENERY:
                writeSceneryData(pro);
                break;
            case Pro::OBJECT_TYPE::WALL:
                writeWallData(pro);
                break;
            case Pro::OBJECT_TYPE::TILE:
                writeTileData(pro);
                break;
            case Pro::OBJECT_TYPE::MISC:
                writeMiscData(pro);
                break;
        }

        utils.flush();

        spdlog::debug("Successfully wrote PRO file: {} ({} bytes)",
            getPath().string(), utils.getBytesWritten());
        return true;

    } catch (const WriteException& e) {
        spdlog::error("Failed to write PRO file {}: {}", getPath().string(), e.what());
        return false;
    } catch (const std::exception& e) {
        spdlog::error("Unexpected error writing PRO file {}: {}", getPath().string(), e.what());
        return false;
    }
}

void ProWriter::writeHeader(const Pro& pro) {
    auto& utils = getBinaryUtils();

    // Common header (layout shared with ProReader via the visitor); each field is
    // emitted as a big-endian 32-bit word.
    visitProHeaderFields(pro, [&utils](const auto& field) {
        utils.writeBE32(static_cast<uint32_t>(field));
    });

    spdlog::trace("ProWriter: Wrote header for PID {}", pro.header.PID);
}

void ProWriter::writeItemData(const Pro& pro) {
    auto& utils = getBinaryUtils();

    // flagsExt + SID are written by the common prefix in write().
    utils.writeBE32(pro.objectSubtypeId());

    utils.writeBE32(pro.commonItemData.materialId);
    utils.writeBE32(pro.commonItemData.itemSize);
    utils.writeBE32(pro.commonItemData.weight);
    utils.writeBE32(pro.commonItemData.basePrice);
    utils.writeBE32Signed(pro.commonItemData.inventoryFID);
    utils.writeU8(pro.commonItemData.soundId);

    // Write item-type-specific data
    Pro::ITEM_TYPE itemType = static_cast<Pro::ITEM_TYPE>(pro.objectSubtypeId());

    switch (itemType) {
        case Pro::ITEM_TYPE::ARMOR:
            writeArmorData(pro);
            break;
        case Pro::ITEM_TYPE::CONTAINER:
            writeContainerData(pro);
            break;
        case Pro::ITEM_TYPE::DRUG:
            writeDrugData(pro);
            break;
        case Pro::ITEM_TYPE::WEAPON:
            writeWeaponData(pro);
            break;
        case Pro::ITEM_TYPE::AMMO:
            writeAmmoData(pro);
            break;
        case Pro::ITEM_TYPE::MISC:
            writeMiscItemData(pro);
            break;
        case Pro::ITEM_TYPE::KEY:
            writeKeyData(pro);
            break;
    }

    spdlog::trace("ProWriter: Wrote item data for type {}", static_cast<int>(itemType));
}

void ProWriter::writeArmorData(const Pro& pro) {
    auto& utils = getBinaryUtils();

    utils.writeBE32(pro.armorData.armorClass);

    // Write damage resistance array (7 damage types)
    for (int i = 0; i < Pro::DAMAGE_TYPES_ARMOR; ++i) {
        utils.writeBE32(pro.armorData.damageResist[i]);
    }

    // Write damage threshold array (7 damage types)
    for (int i = 0; i < Pro::DAMAGE_TYPES_ARMOR; ++i) {
        utils.writeBE32(pro.armorData.damageThreshold[i]);
    }

    utils.writeBE32(pro.armorData.perk);
    utils.writeBE32Signed(pro.armorData.armorMaleFID);
    utils.writeBE32Signed(pro.armorData.armorFemaleFID);

    spdlog::trace("ProWriter: Wrote armor data (AC: {})", pro.armorData.armorClass);
}

void ProWriter::writeContainerData(const Pro& pro) {
    auto& utils = getBinaryUtils();

    utils.writeBE32(pro.containerData.maxSize);
    utils.writeBE32(pro.containerData.openFlags);

    spdlog::trace("ProWriter: Wrote container data (max size: {})", pro.containerData.maxSize);
}

void ProWriter::writeDrugData(const Pro& pro) {
    auto& utils = getBinaryUtils();

    // Write immediate effect stats (which stats to modify)
    utils.writeBE32(pro.drugData.stat0);
    utils.writeBE32(pro.drugData.stat1);
    utils.writeBE32(pro.drugData.stat2);

    // Write immediate effect amounts (how much to modify)
    utils.writeBE32Signed(pro.drugData.amount0);
    utils.writeBE32Signed(pro.drugData.amount1);
    utils.writeBE32Signed(pro.drugData.amount2);

    // Write first delayed effect data
    utils.writeBE32(pro.drugData.duration1);
    utils.writeBE32Signed(pro.drugData.amount0_1);
    utils.writeBE32Signed(pro.drugData.amount1_1);
    utils.writeBE32Signed(pro.drugData.amount2_1);

    // Write second delayed effect data
    utils.writeBE32(pro.drugData.duration2);
    utils.writeBE32Signed(pro.drugData.amount0_2);
    utils.writeBE32Signed(pro.drugData.amount1_2);
    utils.writeBE32Signed(pro.drugData.amount2_2);

    // Write addiction data
    utils.writeBE32(pro.drugData.addictionRate);
    utils.writeBE32(pro.drugData.addictionEffect);
    utils.writeBE32(pro.drugData.addictionOnset);

    spdlog::trace("ProWriter: Wrote drug data (addiction rate: {}%)", pro.drugData.addictionRate);
}

void ProWriter::writeWeaponData(const Pro& pro) {
    auto& utils = getBinaryUtils();

    utils.writeBE32(pro.weaponData.animationCode);
    // Match FISSION's protoItemDataRead order so the runtime loads authored files correctly.
    utils.writeBE32(pro.weaponData.damageMin);
    utils.writeBE32(pro.weaponData.damageMax);
    utils.writeBE32(pro.weaponData.damageType);
    utils.writeBE32(pro.weaponData.rangePrimary);
    utils.writeBE32(pro.weaponData.rangeSecondary);
    utils.writeBE32Signed(pro.weaponData.projectilePID);
    utils.writeBE32(pro.weaponData.minimumStrength);
    utils.writeBE32(pro.weaponData.actionCostPrimary);
    utils.writeBE32(pro.weaponData.actionCostSecondary);
    utils.writeBE32Signed(pro.weaponData.criticalFailureType);
    utils.writeBE32(pro.weaponData.perk);
    utils.writeBE32(pro.weaponData.burstRounds);
    utils.writeBE32(pro.weaponData.ammoType);
    utils.writeBE32Signed(pro.weaponData.ammoPID);
    utils.writeBE32(pro.weaponData.ammoCapacity);
    utils.writeU8(pro.weaponData.soundId);

    spdlog::trace("ProWriter: Wrote weapon data (damage: {}-{})",
        pro.weaponData.damageMin, pro.weaponData.damageMax);
}

void ProWriter::writeAmmoData(const Pro& pro) {
    auto& utils = getBinaryUtils();

    utils.writeBE32(pro.ammoData.caliber);
    utils.writeBE32(pro.ammoData.quantity);
    utils.writeBE32Signed(pro.ammoData.armorClassModifier);
    utils.writeBE32Signed(pro.ammoData.damageResistModifier);
    utils.writeBE32Signed(pro.ammoData.damageMultiplier);
    utils.writeBE32Signed(pro.ammoData.damageDivisor);

    spdlog::trace("ProWriter: Wrote ammo data (caliber: {}, quantity: {})",
        pro.ammoData.caliber, pro.ammoData.quantity);
}

void ProWriter::writeMiscItemData(const Pro& pro) {
    auto& utils = getBinaryUtils();

    // All three fields: the engine rejects a misc item proto that stops short of `charges`.
    utils.writeBE32Signed(pro.miscData.powerTypePid);
    utils.writeBE32(pro.miscData.powerType);
    utils.writeBE32(pro.miscData.charges);

    spdlog::trace("ProWriter: Wrote misc item data (power type: {}, charges: {})",
        pro.miscData.powerType, pro.miscData.charges);
}

void ProWriter::writeKeyData(const Pro& pro) {
    auto& utils = getBinaryUtils();

    utils.writeBE32Signed(pro.keyData.keyCode);

    spdlog::trace("ProWriter: Wrote key data (key ID: {})", pro.keyData.keyCode);
}

void ProWriter::writeCritterData(const Pro& pro) {
    auto& utils = getBinaryUtils();
    const auto& critterData = pro.critterData;

    utils.writeBE32(critterData.headFID);
    utils.writeBE32(critterData.aiPacket);
    utils.writeBE32(critterData.teamNumber);
    utils.writeBE32(critterData.flags);

    // S P E C I A L stats (7 base stats)
    for (int i = 0; i < Pro::SPECIAL_STATS_COUNT; ++i) {
        utils.writeBE32Signed(critterData.specialStats[i]);
    }

    utils.writeBE32Signed(critterData.maxHitPoints);
    utils.writeBE32Signed(critterData.actionPoints);
    utils.writeBE32Signed(critterData.armorClass);
    utils.writeBE32Signed(critterData.unarmedDamage);
    utils.writeBE32Signed(critterData.meleeDamage);
    utils.writeBE32Signed(critterData.carryWeightMax);
    utils.writeBE32Signed(critterData.sequence);
    utils.writeBE32Signed(critterData.healingRate);
    utils.writeBE32Signed(critterData.criticalChance);
    utils.writeBE32Signed(critterData.betterCriticals);

    // Damage threshold (7 damage types)
    for (int i = 0; i < Pro::DAMAGE_TYPES_ARMOR; ++i) {
        utils.writeBE32Signed(critterData.damageThreshold[i]);
    }

    // Damage resist (9 damage types)
    for (int i = 0; i < Pro::DAMAGE_TYPES_CRITTER; ++i) {
        utils.writeBE32Signed(critterData.damageResist[i]);
    }

    utils.writeBE32Signed(critterData.age);
    utils.writeBE32Signed(critterData.gender);

    // Bonus SPECIAL stats (7 stats)
    for (int i = 0; i < Pro::SPECIAL_STATS_COUNT; ++i) {
        utils.writeBE32Signed(critterData.bonusSpecialStats[i]);
    }

    utils.writeBE32Signed(critterData.bonusHealthPoints);
    utils.writeBE32Signed(critterData.bonusActionPoints);
    utils.writeBE32Signed(critterData.bonusArmorClass);
    utils.writeBE32Signed(critterData.bonusUnarmedDamage);
    utils.writeBE32Signed(critterData.bonusMeleeDamage);
    utils.writeBE32Signed(critterData.bonusCarryWeight);
    utils.writeBE32Signed(critterData.bonusSequence);
    utils.writeBE32Signed(critterData.bonusHealingRate);
    utils.writeBE32Signed(critterData.bonusCriticalChance);
    utils.writeBE32Signed(critterData.bonusBetterCriticals);

    // Bonus damage threshold stats (7 values).
    for (int i = 0; i < Pro::BONUS_DAMAGE_THRESHOLD_COUNT; ++i) {
        utils.writeBE32Signed(critterData.bonusDamageThreshold[i]);
    }

    // Bonus damage resistance stats, including radiation and poison (9 values).
    for (int i = 0; i < Pro::BONUS_DAMAGE_RESISTANCE_COUNT; ++i) {
        utils.writeBE32Signed(critterData.bonusDamageResistance[i]);
    }

    utils.writeBE32Signed(critterData.bonusAge);
    utils.writeBE32Signed(critterData.bonusGender);

    // Skills (18 different skills)
    for (int i = 0; i < Pro::SKILLS_COUNT; ++i) {
        utils.writeBE32Signed(critterData.skills[i]);
    }

    utils.writeBE32Signed(critterData.bodyType);
    utils.writeBE32Signed(critterData.experienceForKill);
    utils.writeBE32Signed(critterData.killType);
    utils.writeBE32Signed(critterData.damageType);

    spdlog::debug("ProWriter: Critter data written - headFID: {}, aiPacket: {}, teamNumber: {}",
        critterData.headFID, critterData.aiPacket, critterData.teamNumber);
}

void ProWriter::writeSceneryData(const Pro& pro) {
    auto& utils = getBinaryUtils();
    const auto& sceneryData = pro.sceneryData;

    // Write scenery subtype first
    utils.writeBE32(pro.objectSubtypeId());

    utils.writeBE32(sceneryData.materialId);
    utils.writeU8(sceneryData.soundId);

    // Write subtype-specific data based on scenery type
    Pro::SCENERY_TYPE sceneryType = static_cast<Pro::SCENERY_TYPE>(pro.objectSubtypeId());

    switch (sceneryType) {
        case Pro::SCENERY_TYPE::DOOR:
            utils.writeBE32(sceneryData.doorData.openFlags);
            utils.writeBE32(sceneryData.doorData.keyCode);
            break;
        case Pro::SCENERY_TYPE::STAIRS:
            utils.writeBE32(sceneryData.stairsData.destinationBuiltTile);
            utils.writeBE32(sceneryData.stairsData.destinationMap);
            break;
        case Pro::SCENERY_TYPE::ELEVATOR:
            utils.writeBE32(sceneryData.elevatorData.type);
            utils.writeBE32(sceneryData.elevatorData.level);
            break;
        case Pro::SCENERY_TYPE::LADDER_UP:
        case Pro::SCENERY_TYPE::LADDER_DOWN:
            utils.writeBE32(sceneryData.ladderData.destinationBuiltTile);
            break;
        case Pro::SCENERY_TYPE::GENERIC:
            utils.writeBE32(sceneryData.genericData.genericFlags);
            break;
    }

    spdlog::debug("ProWriter: Scenery data written - materialId: {}, soundId: {}, type: {}",
        sceneryData.materialId, sceneryData.soundId, static_cast<int>(sceneryType));
}

void ProWriter::writeWallData(const Pro& pro) {
    auto& utils = getBinaryUtils();

    // flagsExt + SID are written by the common prefix in write().
    utils.writeBE32(pro.wallData.materialId);

    spdlog::debug("ProWriter: Wall data written - materialId: {}", pro.wallData.materialId);
}

void ProWriter::writeTileData(const Pro& pro) {
    auto& utils = getBinaryUtils();

    utils.writeBE32(pro.tileData.materialId);

    spdlog::debug("ProWriter: Tile data written - materialId: {}", pro.tileData.materialId);
}

void ProWriter::writeMiscData(const Pro& pro) {
    auto& utils = getBinaryUtils();

    // MISC's only type-specific field is its extended flags: the common prefix in
    // write() skips flagsExt for MISC, so the proto's final field is its
    // extendedFlags (matching Fallout 2 CE's OBJ_TYPE_MISC layout). Write the real
    // value instead of zero so a read->write round-trip preserves it.
    utils.writeBE32(pro.commonItemData.flagsExt);

    spdlog::debug("ProWriter: Misc data written - flagsExt: {}", pro.commonItemData.flagsExt);
}

} // namespace geck
