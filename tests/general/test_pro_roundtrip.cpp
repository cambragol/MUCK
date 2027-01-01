#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <filesystem>

#include "format/pro/Pro.h"
#include "reader/pro/ProReader.h"
#include "writer/pro/ProWriter.h"
#include "support/Fixtures.h"
#include "support/ProBuilder.h"
#include "support/TempFile.h"

using namespace geck::test;

// ---------------------------------------------------------------------------
// Level 1: generic read -> write -> read integrity using the shipped fixture.
// Proves that a real .pro parsed by ProReader, serialized by ProWriter, and
// re-parsed produces identical state AND identical on-disk bytes.
// ---------------------------------------------------------------------------
TEST_CASE("New FISSION ITEM defaults match proto_item_init and subtype initializers", "[pro][fission][item][defaults]") {
    constexpr uint32_t BASE_PROTO_FLAGS = 0xA0000008u;
    constexpr uint32_t BASE_EXTENDED_FLAGS = 0x0000A000u;

    geck::Pro armor{ "armor.pro" };
    armor.initializeFissionItemDefaults(geck::Pro::ITEM_TYPE::ARMOR);
    REQUIRE(armor.itemType() == geck::Pro::ITEM_TYPE::ARMOR);
    CHECK(armor.header.FID == 0x01000000);
    CHECK(armor.header.flags == BASE_PROTO_FLAGS);
    CHECK(armor.commonItemData.SID == 0xFFFFFFFFu);
    CHECK(armor.commonItemData.flagsExt == BASE_EXTENDED_FLAGS);
    CHECK(armor.commonItemData.materialId == 1u);
    CHECK(armor.commonItemData.itemSize == 1u);
    CHECK(armor.commonItemData.weight == 10u);
    CHECK(armor.commonItemData.basePrice == 0u);
    CHECK(armor.commonItemData.inventoryFID == -1);
    CHECK(armor.commonItemData.soundId == static_cast<uint8_t>('0'));
    CHECK(armor.armorData.perk == 0xFFFFFFFFu);
    CHECK(armor.armorData.armorMaleFID == -1);
    CHECK(armor.armorData.armorFemaleFID == -1);

    geck::Pro container{ "container.pro" };
    container.initializeFissionItemDefaults(geck::Pro::ITEM_TYPE::CONTAINER);
    CHECK(container.containerData.maxSize == 250u);
    CHECK(container.containerData.openFlags == 0u);
    CHECK(container.commonItemData.flagsExt == (BASE_EXTENDED_FLAGS | 0x00000800u));

    geck::Pro drug{ "drug.pro" };
    drug.initializeFissionItemDefaults(geck::Pro::ITEM_TYPE::DRUG);
    CHECK(drug.drugData.stat0 == 0u);
    CHECK(drug.drugData.stat1 == 0xFFFFFFFFu);
    CHECK(drug.drugData.stat2 == 0xFFFFFFFFu);
    CHECK(drug.commonItemData.flagsExt == (BASE_EXTENDED_FLAGS | 0x00001000u));

    geck::Pro weapon{ "weapon.pro" };
    weapon.initializeFissionItemDefaults(geck::Pro::ITEM_TYPE::WEAPON);
    CHECK(weapon.weaponData.projectilePID == -1);
    CHECK(weapon.weaponData.criticalFailureType == 0);
    CHECK(weapon.weaponData.perk == 0xFFFFFFFFu);
    CHECK(weapon.weaponData.ammoPID == -1);

    geck::Pro ammo{ "ammo.pro" };
    ammo.initializeFissionItemDefaults(geck::Pro::ITEM_TYPE::AMMO);
    CHECK(ammo.ammoData.quantity == 20u);
    CHECK(ammo.ammoData.damageMultiplier == 1);
    CHECK(ammo.ammoData.damageDivisor == 1);

    geck::Pro miscItem{ "misc-item.pro" };
    miscItem.initializeFissionItemDefaults(geck::Pro::ITEM_TYPE::MISC);
    CHECK(miscItem.miscData.powerTypePid == -1);
    CHECK(miscItem.miscData.powerType == 20u);
    CHECK(miscItem.miscData.charges == 0u);

    geck::Pro key{ "key.pro" };
    key.initializeFissionItemDefaults(geck::Pro::ITEM_TYPE::KEY);
    CHECK(key.keyData.keyCode == -1);
    CHECK(key.commonItemData.flagsExt == (BASE_EXTENDED_FLAGS | 0x00001000u));
}

TEST_CASE("New FISSION CRITTER defaults match proto_critter_init", "[pro][fission][critter][defaults]") {
    geck::Pro critter{ "critter.pro" };
    critter.header.PID = static_cast<int32_t>(geck::Pro::makePid(geck::Pro::OBJECT_TYPE::CRITTER, 0x1234));
    critter.header.message_id = 0x12345678u;

    critter.initializeFissionCritterDefaults();

    CHECK(critter.header.PID == static_cast<int32_t>(geck::Pro::makePid(geck::Pro::OBJECT_TYPE::CRITTER, 0x1234)));
    CHECK(critter.header.message_id == 0x12345678u);
    CHECK(critter.header.FID == 0x01000000);
    CHECK(critter.header.light_distance == 0u);
    CHECK(critter.header.light_intensity == 0u);
    CHECK(critter.header.flags == 0x20000000u);
    CHECK(critter.commonItemData.flagsExt == 0x00006000u);
    CHECK(critter.commonItemData.SID == 0xFFFFFFFFu);
    CHECK(critter.critterData.headFID == 0xFFFFFFFFu);
    CHECK(critter.critterData.aiPacket == 1u);
    CHECK(critter.critterData.teamNumber == 0u);
    CHECK(critter.critterData.flags == 0u);
    for (const auto value : critter.critterData.specialStats) CHECK(value == 5);
    CHECK(critter.critterData.damageResist[5] == 100);
    CHECK(critter.critterData.age == 25);
    CHECK(critter.critterData.gender == 0);
    CHECK(critter.critterData.bodyType == 0);
    CHECK(critter.critterData.experienceForKill == 60);
    CHECK(critter.critterData.killType == 0);
    CHECK(critter.critterData.damageType == 0);
    for (const auto value : critter.critterData.skills) CHECK(value == 0);
    for (const auto value : critter.critterData.bonusSpecialStats) CHECK(value == 0);
    for (const auto value : critter.critterData.bonusDamageThreshold) CHECK(value == 0);
    for (const auto value : critter.critterData.bonusDamageResistance) CHECK(value == 0);
}

TEST_CASE("New FISSION MISC defaults match proto_misc_init", "[pro][fission][misc][defaults]") {
    geck::Pro misc{ "new-misc.pro" };
    misc.header.PID = static_cast<int32_t>(geck::Pro::makePid(geck::Pro::OBJECT_TYPE::MISC, 0x1234));
    misc.header.message_id = 0x12345678u;

    misc.initializeFissionMiscDefaults();

    CHECK(misc.header.PID == static_cast<int32_t>(geck::Pro::makePid(geck::Pro::OBJECT_TYPE::MISC, 0x1234)));
    CHECK(misc.header.message_id == 0x12345678u);
    CHECK(misc.header.FID == 0x05000000);
    CHECK(misc.header.light_distance == 0u);
    CHECK(misc.header.light_intensity == 0u);
    CHECK(misc.header.flags == 0u);
    CHECK(misc.miscObjectData.extendedFlags == 0u);
}

TEST_CASE("New FISSION TILE defaults match proto_tile_init", "[pro][fission][tile][defaults]") {
    geck::Pro tile{ "tile.pro" };
    tile.header.PID = static_cast<int32_t>(geck::Pro::makePid(geck::Pro::OBJECT_TYPE::TILE, 0x1234));
    tile.header.message_id = 0x12345678u;

    tile.initializeFissionTileDefaults();

    CHECK(tile.header.PID == static_cast<int32_t>(geck::Pro::makePid(geck::Pro::OBJECT_TYPE::TILE, 0x1234)));
    CHECK(tile.header.message_id == 0x12345678u);
    CHECK(tile.header.FID == 0x04000000);
    CHECK(tile.tileData.flags == 0u);
    CHECK(tile.tileData.extendedFlags == 0x00002000u);
    CHECK(tile.tileData.SID == 0xFFFFFFFFu);
    CHECK(tile.tileData.materialId == 1u);
}

TEST_CASE("PRO generic round-trip preserves bytes and state", "[pro][roundtrip]") {
    const std::filesystem::path fixture = dataPath("test_item_drug_radx.pro");

    geck::ProReader reader{};
    auto original = reader.openFile(fixture);
    REQUIRE(original != nullptr);
    REQUIRE(original->type() == geck::Pro::OBJECT_TYPE::ITEM);
    REQUIRE(original->itemType() == geck::Pro::ITEM_TYPE::DRUG);

    TempFile tmpFile{ "test_pro_roundtrip_drug", ".pro" };
    const auto& tempPath = tmpFile.path();

    {
        geck::ProWriter writer{};
        writer.openFile(tempPath);
        REQUIRE(writer.write(*original));
    } // writer destructor closes/flushes the stream before we read it back

    // On-disk bytes must be identical to the source fixture.
    const auto originalBytes = readAllBytes(fixture);
    const auto rewrittenBytes = readAllBytes(tempPath);
    REQUIRE(rewrittenBytes == originalBytes);

    // Re-parse the rewritten file and compare the fields that matter for this
    // object type. This guards against a writer that happens to round-trip
    // bytes by luck but a reader that reinterprets them differently.
    geck::ProReader reader2{};
    auto reparsed = reader2.openFile(tempPath);
    REQUIRE(reparsed != nullptr);

    REQUIRE(reparsed->type() == original->type());
    REQUIRE(reparsed->itemType() == original->itemType());

    REQUIRE(reparsed->header.PID == original->header.PID);
    REQUIRE(reparsed->header.message_id == original->header.message_id);
    REQUIRE(reparsed->header.FID == original->header.FID);
    REQUIRE(reparsed->header.light_distance == original->header.light_distance);
    REQUIRE(reparsed->header.light_intensity == original->header.light_intensity);
    REQUIRE(reparsed->header.flags == original->header.flags);

    REQUIRE(reparsed->commonItemData.flagsExt == original->commonItemData.flagsExt);
    REQUIRE(reparsed->commonItemData.SID == original->commonItemData.SID);
    REQUIRE(reparsed->commonItemData.materialId == original->commonItemData.materialId);
    REQUIRE(reparsed->commonItemData.itemSize == original->commonItemData.itemSize);
    REQUIRE(reparsed->commonItemData.weight == original->commonItemData.weight);
    REQUIRE(reparsed->commonItemData.basePrice == original->commonItemData.basePrice);
    REQUIRE(reparsed->commonItemData.inventoryFID == original->commonItemData.inventoryFID);
    REQUIRE(reparsed->commonItemData.soundId == original->commonItemData.soundId);

    REQUIRE(reparsed->drugData.stat0 == original->drugData.stat0);
    REQUIRE(reparsed->drugData.stat1 == original->drugData.stat1);
    REQUIRE(reparsed->drugData.stat2 == original->drugData.stat2);
    REQUIRE(reparsed->drugData.amount0 == original->drugData.amount0);
    REQUIRE(reparsed->drugData.amount1 == original->drugData.amount1);
    REQUIRE(reparsed->drugData.amount2 == original->drugData.amount2);
    REQUIRE(reparsed->drugData.duration1 == original->drugData.duration1);
    REQUIRE(reparsed->drugData.amount0_1 == original->drugData.amount0_1);
    REQUIRE(reparsed->drugData.amount1_1 == original->drugData.amount1_1);
    REQUIRE(reparsed->drugData.amount2_1 == original->drugData.amount2_1);
    REQUIRE(reparsed->drugData.duration2 == original->drugData.duration2);
    REQUIRE(reparsed->drugData.amount0_2 == original->drugData.amount0_2);
    REQUIRE(reparsed->drugData.amount1_2 == original->drugData.amount1_2);
    REQUIRE(reparsed->drugData.amount2_2 == original->drugData.amount2_2);
    REQUIRE(reparsed->drugData.addictionRate == original->drugData.addictionRate);
    REQUIRE(reparsed->drugData.addictionEffect == original->drugData.addictionEffect);
    REQUIRE(reparsed->drugData.addictionOnset == original->drugData.addictionOnset);
}

// ---------------------------------------------------------------------------
// Level 2: wall flagsExt/SID guard. ProWriter::writeWallData previously serialized hard
// zeros for the extended flags and SID fields (writeBE32(0)), silently losing
// any non-zero engine values. Wall .pro files are derived purely from the PID
// type nibble (Pro::type() == (PID & 0x0F000000) >> 24), so a faithful wall
// prototype can be constructed entirely in memory without a fixture.
//
// We set flagsExt and SID to distinctive non-zero sentinels, write, read back,
// and assert they survive. Against the old writeBE32(0) code these reads return
// 0 and the test FAILS; against the fix they round-trip and the test PASSES.
// ---------------------------------------------------------------------------
TEST_CASE("PRO wall round-trip preserves flagsExt and SID", "[pro][roundtrip][wall]") {
    TempFile tmpFile{ "test_pro_roundtrip_wall", ".pro" };
    const auto& tempPath = tmpFile.path();

    // PID type nibble == 3 selects OBJECT_TYPE::WALL. The remaining bits are
    // an arbitrary but distinctive prototype index, preserved verbatim.
    constexpr int32_t WALL_PID = static_cast<int32_t>(
        (static_cast<uint32_t>(geck::Pro::OBJECT_TYPE::WALL) << 24) | 0x00000005u);

    constexpr uint32_t SENTINEL_FLAGS_EXT = 0xABCD1234u;
    constexpr uint32_t SENTINEL_SID = 0x42u;
    constexpr uint32_t SENTINEL_MATERIAL = 0x07u;

    geck::Pro wall{ tempPath };
    wall.header.PID = WALL_PID;
    wall.header.message_id = 1234;
    wall.header.FID = 0x04000010;
    wall.header.light_distance = 8;
    wall.header.light_intensity = 65536;
    wall.header.flags = 0x00000020; // arbitrary distinctive header flags
    wall.commonItemData.flagsExt = SENTINEL_FLAGS_EXT;
    wall.commonItemData.SID = SENTINEL_SID;
    wall.wallData.materialId = SENTINEL_MATERIAL;

    REQUIRE(wall.type() == geck::Pro::OBJECT_TYPE::WALL);

    {
        geck::ProWriter writer{};
        writer.openFile(tempPath);
        REQUIRE(writer.write(wall));
    } // flush + close before reading back

    geck::ProReader reader{};
    auto reparsed = reader.openFile(tempPath);
    REQUIRE(reparsed != nullptr);
    REQUIRE(reparsed->type() == geck::Pro::OBJECT_TYPE::WALL);

    // Header integrity.
    REQUIRE(reparsed->header.PID == WALL_PID);
    REQUIRE(reparsed->header.message_id == 1234);
    REQUIRE(reparsed->header.FID == 0x04000010);
    REQUIRE(reparsed->header.light_distance == 8);
    REQUIRE(reparsed->header.light_intensity == 65536);
    REQUIRE(reparsed->header.flags == 0x00000020);

    // The actual wall-fix regression assertions: these are the fields the old
    // writer zeroed out.
    REQUIRE(reparsed->commonItemData.flagsExt == SENTINEL_FLAGS_EXT);
    REQUIRE(reparsed->commonItemData.SID == SENTINEL_SID);
    REQUIRE(reparsed->wallData.materialId == SENTINEL_MATERIAL);
}

// ---------------------------------------------------------------------------
// Level 3: per-type read->write->read for the non-item object types, built in
// memory (type comes from the PID nibble). These guard the reader/writer field
// schema against drift - notably that CRITTER and SCENERY write the common
// flagsExt/SID prefix that the reader reads (writeCritterData/writeSceneryData
// previously omitted them, corrupting saved critter/scenery prototypes).
// ---------------------------------------------------------------------------

TEST_CASE("PRO critter round-trip preserves all signed FISSION stat fields in native order", "[pro][roundtrip][critter]") {
    TempFile tmpFile{ "test_pro_roundtrip_critter", ".pro" };
    const auto& tempPath = tmpFile.path();

    geck::Pro critter{ tempPath };
    critter.header.PID = static_cast<int32_t>(
        (static_cast<uint32_t>(geck::Pro::OBJECT_TYPE::CRITTER) << 24) | 0x42u);
    critter.header.message_id = 111;
    critter.header.FID = 0x01000005;
    critter.header.light_distance = 6;
    critter.header.light_intensity = 65536;
    critter.header.flags = 0x00000040;
    critter.commonItemData.flagsExt = 0xDEADBEEFu;
    critter.commonItemData.SID = 0x1234u;

    auto& c = critter.critterData;
    c.headFID = 0xFFFFFFFFu;
    c.aiPacket = 701;
    c.teamNumber = 702;
    c.flags = 0x80004002u;
    for (int i = 0; i < geck::Pro::SPECIAL_STATS_COUNT; ++i) {
        c.specialStats[i] = -10 - i;
        c.bonusSpecialStats[i] = -110 - i;
    }
    c.maxHitPoints = -20;
    c.actionPoints = 21;
    c.armorClass = -22;
    c.unarmedDamage = -23;
    c.meleeDamage = 24;
    c.carryWeightMax = -25;
    c.sequence = 26;
    c.healingRate = -27;
    c.criticalChance = 28;
    c.betterCriticals = -29;
    for (int i = 0; i < geck::Pro::DAMAGE_TYPES_ARMOR; ++i) {
        c.damageThreshold[i] = -30 - i;
        c.bonusDamageThreshold[i] = -70 - i;
    }
    for (int i = 0; i < geck::Pro::DAMAGE_TYPES_CRITTER; ++i) {
        c.damageResist[i] = 40 + i;
        c.bonusDamageResistance[i] = -80 - i;
    }
    c.age = 101;
    c.gender = 1;
    c.bonusHealthPoints = -120;
    c.bonusActionPoints = -121;
    c.bonusArmorClass = -122;
    c.bonusUnarmedDamage = -123;
    c.bonusMeleeDamage = -124;
    c.bonusCarryWeight = -125;
    c.bonusSequence = -126;
    c.bonusHealingRate = -127;
    c.bonusCriticalChance = -128;
    c.bonusBetterCriticals = -129;
    c.bonusAge = -130;
    c.bonusGender = -131;
    for (int i = 0; i < geck::Pro::SKILLS_COUNT; ++i) c.skills[i] = -200 - i;
    c.bodyType = 2;
    c.experienceForKill = 999;
    c.killType = -1;
    c.damageType = 6;

    REQUIRE(critter.type() == geck::Pro::OBJECT_TYPE::CRITTER);
    const geck::Pro got = proRoundTrip(critter, tempPath);

    REQUIRE(got.type() == geck::Pro::OBJECT_TYPE::CRITTER);
    CHECK(got.header.PID == critter.header.PID);
    CHECK(got.header.flags == critter.header.flags);
    CHECK(got.commonItemData.flagsExt == 0xDEADBEEFu);
    CHECK(got.commonItemData.SID == 0x1234u);
    CHECK(got.critterData.headFID == 0xFFFFFFFFu);
    CHECK(got.critterData.flags == 0x80004002u);
    for (int i = 0; i < geck::Pro::SPECIAL_STATS_COUNT; ++i) {
        CHECK(got.critterData.specialStats[i] == -10 - i);
        CHECK(got.critterData.bonusSpecialStats[i] == -110 - i);
    }
    CHECK(got.critterData.maxHitPoints == -20);
    CHECK(got.critterData.actionPoints == 21);
    CHECK(got.critterData.armorClass == -22);
    CHECK(got.critterData.unarmedDamage == -23);
    CHECK(got.critterData.meleeDamage == 24);
    CHECK(got.critterData.carryWeightMax == -25);
    CHECK(got.critterData.sequence == 26);
    CHECK(got.critterData.healingRate == -27);
    CHECK(got.critterData.criticalChance == 28);
    CHECK(got.critterData.betterCriticals == -29);
    for (int i = 0; i < geck::Pro::DAMAGE_TYPES_ARMOR; ++i) {
        CHECK(got.critterData.damageThreshold[i] == -30 - i);
        CHECK(got.critterData.bonusDamageThreshold[i] == -70 - i);
    }
    for (int i = 0; i < geck::Pro::DAMAGE_TYPES_CRITTER; ++i) {
        CHECK(got.critterData.damageResist[i] == 40 + i);
        CHECK(got.critterData.bonusDamageResistance[i] == -80 - i);
    }
    CHECK(got.critterData.age == 101);
    CHECK(got.critterData.gender == 1);
    CHECK(got.critterData.bonusHealthPoints == -120);
    CHECK(got.critterData.bonusActionPoints == -121);
    CHECK(got.critterData.bonusArmorClass == -122);
    CHECK(got.critterData.bonusUnarmedDamage == -123);
    CHECK(got.critterData.bonusMeleeDamage == -124);
    CHECK(got.critterData.bonusCarryWeight == -125);
    CHECK(got.critterData.bonusSequence == -126);
    CHECK(got.critterData.bonusHealingRate == -127);
    CHECK(got.critterData.bonusCriticalChance == -128);
    CHECK(got.critterData.bonusBetterCriticals == -129);
    CHECK(got.critterData.bonusAge == -130);
    CHECK(got.critterData.bonusGender == -131);
    for (int i = 0; i < geck::Pro::SKILLS_COUNT; ++i) CHECK(got.critterData.skills[i] == -200 - i);
    CHECK(got.critterData.bodyType == 2);
    CHECK(got.critterData.experienceForKill == 999);
    CHECK(got.critterData.killType == -1);
    CHECK(got.critterData.damageType == 6);
}

TEST_CASE("PRO reader accepts legacy 412-byte CRITTER records", "[pro][roundtrip][critter][legacy]") {
    TempFile tmpFile{ "test_pro_roundtrip_critter_legacy", ".pro" };
    const auto& tempPath = tmpFile.path();

    geck::Pro critter{ tempPath };
    critter.header.PID = static_cast<int32_t>(
        (static_cast<uint32_t>(geck::Pro::OBJECT_TYPE::CRITTER) << 24) | 0x43u);
    critter.header.message_id = 112;
    critter.header.FID = 0x01000005;
    critter.commonItemData.flagsExt = 0x6000u;
    critter.commonItemData.SID = 0xFFFFFFFFu;
    critter.critterData.headFID = 0xFFFFFFFFu;
    critter.critterData.aiPacket = 1;
    critter.critterData.teamNumber = 0;
    critter.critterData.flags = 0;
    critter.critterData.maxHitPoints = 123;
    critter.critterData.killType = 4;
    critter.critterData.damageType = 6;

    {
        geck::ProWriter writer{};
        writer.openFile(tempPath);
        REQUIRE(writer.write(critter));
    }

    REQUIRE(std::filesystem::file_size(tempPath) == 416u);
    std::filesystem::resize_file(tempPath, 412u);

    geck::ProReader reader{};
    auto reparsed = reader.openFile(tempPath);
    REQUIRE(reparsed != nullptr);
    CHECK(reparsed->type() == geck::Pro::OBJECT_TYPE::CRITTER);
    CHECK(reparsed->critterData.maxHitPoints == 123);
    CHECK(reparsed->critterData.killType == 4);
    CHECK(reparsed->critterData.damageType == 0);
}

TEST_CASE("PRO scenery round-trip preserves the common header and subtype data", "[pro][roundtrip][scenery]") {
    TempFile tmpFile{ "test_pro_roundtrip_scenery", ".pro" };
    const auto& tempPath = tmpFile.path();

    geck::Pro scenery{ tempPath };
    scenery.header.PID = static_cast<int32_t>(
        (static_cast<uint32_t>(geck::Pro::OBJECT_TYPE::SCENERY) << 24) | 0x10u);
    scenery.header.message_id = 222;
    scenery.header.FID = 0x02000003;
    scenery.header.flags = 0x00000080;
    scenery.commonItemData.flagsExt = 0xCAFEF00Du; // <- bug fields
    scenery.commonItemData.SID = 0x5678u;
    scenery.setObjectSubtypeId(static_cast<unsigned int>(geck::Pro::SCENERY_TYPE::STAIRS));
    scenery.sceneryData.materialId = 4;
    scenery.sceneryData.soundId = 9;
    scenery.sceneryData.stairsData.destinationBuiltTile = static_cast<uint32_t>(-1);
    scenery.sceneryData.stairsData.destinationMap = 2;

    REQUIRE(scenery.type() == geck::Pro::OBJECT_TYPE::SCENERY);

    const geck::Pro got = proRoundTrip(scenery, tempPath);

    REQUIRE(got.type() == geck::Pro::OBJECT_TYPE::SCENERY);
    REQUIRE(got.objectSubtypeId() == static_cast<unsigned int>(geck::Pro::SCENERY_TYPE::STAIRS));
    REQUIRE(got.commonItemData.flagsExt == 0xCAFEF00Du);
    REQUIRE(got.commonItemData.SID == 0x5678u);
    REQUIRE(got.sceneryData.materialId == 4);
    REQUIRE(got.sceneryData.soundId == 9);
    REQUIRE(got.sceneryData.stairsData.destinationBuiltTile == 0xFFFFFFFFu);
    REQUIRE(got.sceneryData.stairsData.destinationMap == 2);
}

TEST_CASE("PRO weapon round-trip writes the exact FISSION record and preserves signed sentinels", "[pro][roundtrip][weapon]") {
    TempFile tmpFile{ "test_pro_roundtrip_weapon", ".pro" };
    const auto& tempPath = tmpFile.path();

    geck::Pro weapon{ tempPath };
    weapon.header.PID = static_cast<int32_t>(
        (static_cast<uint32_t>(geck::Pro::OBJECT_TYPE::ITEM) << 24) | 0x20u);
    weapon.header.flags = 0x00000008;
    weapon.commonItemData.flagsExt = 0x11112222u;
    weapon.commonItemData.SID = 0x33u;
    weapon.commonItemData.weight = 5;
    weapon.commonItemData.basePrice = 250;
    weapon.commonItemData.soundId = 7;
    weapon.setObjectSubtypeId(static_cast<unsigned int>(geck::Pro::ITEM_TYPE::WEAPON));
    weapon.weaponData.damageMin = 8;
    weapon.weaponData.damageMax = 16;
    weapon.weaponData.projectilePID = -1;
    weapon.weaponData.criticalFailureType = -1;
    weapon.weaponData.ammoPID = -1;
    weapon.weaponData.ammoCapacity = 30;
    weapon.weaponData.soundId = 4;

    const geck::Pro got = proRoundTrip(weapon, tempPath);

    REQUIRE(got.itemType() == geck::Pro::ITEM_TYPE::WEAPON);
    REQUIRE(got.commonItemData.flagsExt == 0x11112222u);
    REQUIRE(got.commonItemData.SID == 0x33u);
    REQUIRE(got.commonItemData.weight == 5);
    REQUIRE(got.weaponData.damageMin == 8);
    REQUIRE(got.weaponData.damageMax == 16);
    REQUIRE(got.weaponData.projectilePID == -1);
    REQUIRE(got.weaponData.criticalFailureType == -1);
    REQUIRE(got.weaponData.ammoPID == -1);
    REQUIRE(got.weaponData.ammoCapacity == 30);
    REQUIRE(std::filesystem::file_size(tempPath) == 122);
}

TEST_CASE("PRO container round-trip preserves item subtype data", "[pro][roundtrip][item]") {
    TempFile tmpFile{ "test_pro_roundtrip_container", ".pro" };
    const auto& tempPath = tmpFile.path();

    geck::Pro container{ tempPath };
    container.header.PID = static_cast<int32_t>(
        (static_cast<uint32_t>(geck::Pro::OBJECT_TYPE::ITEM) << 24) | 0x30u);
    container.commonItemData.flagsExt = 0x44445555u;
    container.commonItemData.SID = 0x66u;
    container.commonItemData.materialId = 2;
    container.setObjectSubtypeId(static_cast<unsigned int>(geck::Pro::ITEM_TYPE::CONTAINER));
    container.containerData.maxSize = 100;
    container.containerData.openFlags = 0x0Au;

    const geck::Pro got = proRoundTrip(container, tempPath);

    REQUIRE(got.itemType() == geck::Pro::ITEM_TYPE::CONTAINER);
    REQUIRE(got.commonItemData.flagsExt == 0x44445555u);
    REQUIRE(got.commonItemData.SID == 0x66u);
    REQUIRE(got.commonItemData.materialId == 2);
    REQUIRE(got.containerData.maxSize == 100);
    REQUIRE(got.containerData.openFlags == 0x0Au);
}

TEST_CASE("PRO tile round-trip omits the common header prefix", "[pro][roundtrip][tile]") {
    TempFile tmpFile{ "test_pro_roundtrip_tile", ".pro" };
    const auto& tempPath = tmpFile.path();

    // FISSION TILE records store flags, extendedFlags and SID in the final
    // three words of the fixed prefix. These are typed TileData fields, not
    // generic header lighting/flags or the common flagsExt/SID extension.
    geck::Pro tile{ tempPath };
    tile.header.PID = static_cast<int32_t>(
        (static_cast<uint32_t>(geck::Pro::OBJECT_TYPE::TILE) << 24) | 0x55u);
    tile.header.message_id = 321;
    tile.tileData.flags = 0xA1234567u;
    tile.tileData.extendedFlags = 0x89ABCDEFu;
    tile.tileData.SID = 0xFFFFFFFFu;
    tile.tileData.materialId = 3;

    const geck::Pro got = proRoundTrip(tile, tempPath);

    REQUIRE(got.type() == geck::Pro::OBJECT_TYPE::TILE);
    REQUIRE(got.header.PID == tile.header.PID);
    REQUIRE(got.header.message_id == 321);
    REQUIRE(got.tileData.flags == 0xA1234567u);
    REQUIRE(got.tileData.extendedFlags == 0x89ABCDEFu);
    REQUIRE(got.tileData.SID == 0xFFFFFFFFu);
    REQUIRE(got.tileData.materialId == 3);
    REQUIRE(got.protoFlags() == 0xA1234567u);
    CHECK(std::filesystem::file_size(tempPath) == 28u);
}

TEST_CASE("FISSION MISC round-trip preserves native extended flags", "[pro][roundtrip][misc]") {
    TempFile tmpFile{ "test_pro_roundtrip_misc", ".pro" };
    const auto& tempPath = tmpFile.path();

    // FISSION MiscProto carries one type-specific word after the common header:
    // extendedFlags. The record is therefore seven BE32 words (28 bytes).
    geck::Pro misc{ tempPath };
    misc.header.PID = static_cast<int32_t>(
        (static_cast<uint32_t>(geck::Pro::OBJECT_TYPE::MISC) << 24) | 0x11u);
    misc.header.message_id = 654;
    misc.header.light_distance = 7;
    misc.header.light_intensity = 0x10000;
    misc.header.flags = 0x00000004;
    misc.commonItemData.flagsExt = 0x12345678u; // Not part of top-level MISC.
    misc.miscObjectData.extendedFlags = 0xFEDCBA98u;

    const geck::Pro got = proRoundTrip(misc, tempPath);

    REQUIRE(got.type() == geck::Pro::OBJECT_TYPE::MISC);
    REQUIRE(got.header.PID == misc.header.PID);
    REQUIRE(got.header.message_id == 654);
    REQUIRE(got.header.light_distance == 7);
    REQUIRE(got.header.light_intensity == 0x10000);
    REQUIRE(got.header.flags == 0x00000004);
    REQUIRE(got.commonItemData.flagsExt == 0u);
    REQUIRE(got.miscObjectData.extendedFlags == 0xFEDCBA98u);

    // Exactly 7 BE32 fields (PID, message_id, FID, light_distance,
    // light_intensity, flags, extendedFlags) = 28 bytes.
    REQUIRE(std::filesystem::file_size(tempPath) == 28);
}

// ---------------------------------------------------------------------------
// Level 4: the remaining item subtypes (ARMOR/AMMO/MISC-item/KEY) and scenery
// subtypes (DOOR/ELEVATOR/LADDER/GENERIC). These tails were the ones NOT
// previously round-trip covered. Per-index array sentinels (e.g. 10+i) make the
// test fail on any dropped/added/reordered field, guarding the hand-enumerated
// reader/writer schema without introducing a serialization visitor.
// ---------------------------------------------------------------------------

TEST_CASE("PRO armor round-trip preserves resist/threshold arrays and common data", "[pro][roundtrip][item][armor]") {
    TempFile tmpFile{ "test_pro_roundtrip_armor", ".pro" };
    const auto& tempPath = tmpFile.path();

    geck::Pro armor{ tempPath };
    armor.header.PID = static_cast<int32_t>(
        (static_cast<uint32_t>(geck::Pro::OBJECT_TYPE::ITEM) << 24) | 0x12u);
    armor.commonItemData.flagsExt = 0xA1A2A3A4u;
    armor.commonItemData.SID = 0xB5u;
    armor.commonItemData.materialId = 1;
    armor.commonItemData.weight = 25;
    armor.commonItemData.basePrice = 1000;
    armor.commonItemData.inventoryFID = 0x00000123;
    armor.commonItemData.soundId = 0x2A;
    armor.setObjectSubtypeId(static_cast<unsigned int>(geck::Pro::ITEM_TYPE::ARMOR));
    armor.armorData.armorClass = 20;
    for (int i = 0; i < geck::Pro::DAMAGE_TYPES_ARMOR; ++i) {
        armor.armorData.damageResist[i] = static_cast<uint32_t>(10 + i); // per-index -> catches array drift
        armor.armorData.damageThreshold[i] = static_cast<uint32_t>(30 + i);
    }
    armor.armorData.perk = 7;
    armor.armorData.armorMaleFID = 0x0100002A;
    armor.armorData.armorFemaleFID = 0x0100002B;

    const geck::Pro got = proRoundTrip(armor, tempPath);

    REQUIRE(got.itemType() == geck::Pro::ITEM_TYPE::ARMOR);
    REQUIRE(got.commonItemData.flagsExt == 0xA1A2A3A4u);
    REQUIRE(got.commonItemData.SID == 0xB5u);
    REQUIRE(got.commonItemData.materialId == 1);
    REQUIRE(got.commonItemData.weight == 25);
    REQUIRE(got.commonItemData.basePrice == 1000);
    REQUIRE(got.commonItemData.inventoryFID == 0x00000123);
    REQUIRE(got.commonItemData.soundId == 0x2A);
    REQUIRE(got.armorData.armorClass == 20);
    for (int i = 0; i < geck::Pro::DAMAGE_TYPES_ARMOR; ++i) {
        REQUIRE(got.armorData.damageResist[i] == static_cast<uint32_t>(10 + i));
        REQUIRE(got.armorData.damageThreshold[i] == static_cast<uint32_t>(30 + i));
    }
    REQUIRE(got.armorData.perk == 7);
    REQUIRE(got.armorData.armorMaleFID == 0x0100002A);
    REQUIRE(got.armorData.armorFemaleFID == 0x0100002B);
}

TEST_CASE("PRO ammo round-trip preserves the signed damage modifiers", "[pro][roundtrip][item][ammo]") {
    TempFile tmpFile{ "test_pro_roundtrip_ammo", ".pro" };
    const auto& tempPath = tmpFile.path();

    geck::Pro ammo{ tempPath };
    ammo.header.PID = static_cast<int32_t>(
        (static_cast<uint32_t>(geck::Pro::OBJECT_TYPE::ITEM) << 24) | 0x13u);
    ammo.commonItemData.flagsExt = 0xC1C2C3C4u;
    ammo.commonItemData.SID = 0xD5u;
    ammo.commonItemData.soundId = 0x1F;
    ammo.setObjectSubtypeId(static_cast<unsigned int>(geck::Pro::ITEM_TYPE::AMMO));
    ammo.ammoData.caliber = 4;
    ammo.ammoData.quantity = 50;
    ammo.ammoData.armorClassModifier = -3; // signed fields must survive
    ammo.ammoData.damageResistModifier = -10;
    ammo.ammoData.damageMultiplier = 2;
    ammo.ammoData.damageDivisor = -1;

    const geck::Pro got = proRoundTrip(ammo, tempPath);

    REQUIRE(got.itemType() == geck::Pro::ITEM_TYPE::AMMO);
    REQUIRE(got.commonItemData.flagsExt == 0xC1C2C3C4u);
    REQUIRE(got.commonItemData.SID == 0xD5u);
    REQUIRE(got.ammoData.caliber == 4);
    REQUIRE(got.ammoData.quantity == 50);
    REQUIRE(got.ammoData.armorClassModifier == -3);
    REQUIRE(got.ammoData.damageResistModifier == -10);
    REQUIRE(got.ammoData.damageMultiplier == 2);
    REQUIRE(got.ammoData.damageDivisor == -1);
}

TEST_CASE("PRO misc-item round-trip preserves power PID, powerType and charges", "[pro][roundtrip][item][miscitem]") {
    TempFile tmpFile{ "test_pro_roundtrip_miscitem", ".pro" };
    const auto& tempPath = tmpFile.path();

    // ITEM_TYPE::MISC (a misc *item* with powerType/charges) — distinct from the
    // top-level OBJECT_TYPE::MISC object covered above.
    geck::Pro miscItem{ tempPath };
    miscItem.header.PID = static_cast<int32_t>(
        (static_cast<uint32_t>(geck::Pro::OBJECT_TYPE::ITEM) << 24) | 0x14u);
    miscItem.commonItemData.flagsExt = 0xE1E2E3E4u;
    miscItem.commonItemData.SID = 0xF5u;
    miscItem.commonItemData.soundId = 0x0C;
    miscItem.setObjectSubtypeId(static_cast<unsigned int>(geck::Pro::ITEM_TYPE::MISC));
    miscItem.miscData.powerTypePid = -1; // no recharge prototype
    miscItem.miscData.powerType = 3;     // its caliber
    miscItem.miscData.charges = 42;

    const geck::Pro got = proRoundTrip(miscItem, tempPath);

    // FISSION reads all three words for a misc item; the file is the 57-byte item header plus 12.
    REQUIRE(std::filesystem::file_size(tempPath) == 69);
    REQUIRE(got.itemType() == geck::Pro::ITEM_TYPE::MISC);
    REQUIRE(got.commonItemData.flagsExt == 0xE1E2E3E4u);
    REQUIRE(got.commonItemData.SID == 0xF5u);
    REQUIRE(got.miscData.powerTypePid == -1);
    REQUIRE(got.miscData.powerType == 3);
    REQUIRE(got.miscData.charges == 42);
}

TEST_CASE("PRO key round-trip preserves the signed no-key sentinel", "[pro][roundtrip][item][key]") {
    TempFile tmpFile{ "test_pro_roundtrip_key", ".pro" };
    const auto& tempPath = tmpFile.path();

    geck::Pro key{ tempPath };
    key.header.PID = static_cast<int32_t>(
        (static_cast<uint32_t>(geck::Pro::OBJECT_TYPE::ITEM) << 24) | 0x15u);
    key.commonItemData.flagsExt = 0x10203040u;
    key.commonItemData.SID = 0x50u;
    key.commonItemData.soundId = 0x03;
    key.setObjectSubtypeId(static_cast<unsigned int>(geck::Pro::ITEM_TYPE::KEY));
    key.keyData.keyCode = -1;

    const geck::Pro got = proRoundTrip(key, tempPath);

    REQUIRE(got.itemType() == geck::Pro::ITEM_TYPE::KEY);
    REQUIRE(got.commonItemData.flagsExt == 0x10203040u);
    REQUIRE(got.commonItemData.SID == 0x50u);
    REQUIRE(got.keyData.keyCode == -1);
}

TEST_CASE("PRO scenery door round-trip preserves door fields", "[pro][roundtrip][scenery][door]") {
    TempFile tmpFile{ "test_pro_roundtrip_door", ".pro" };
    const auto& tempPath = tmpFile.path();

    geck::Pro door{ tempPath };
    door.header.PID = static_cast<int32_t>(
        (static_cast<uint32_t>(geck::Pro::OBJECT_TYPE::SCENERY) << 24) | 0x21u);
    door.header.flags = 0xA1B2C3D4u;
    door.commonItemData.flagsExt = 0x0A0B0C0Du;
    door.commonItemData.SID = static_cast<uint32_t>(-1);
    door.setObjectSubtypeId(static_cast<unsigned int>(geck::Pro::SCENERY_TYPE::DOOR));
    door.sceneryData.materialId = static_cast<uint32_t>(-1);
    door.sceneryData.soundId = 11;
    door.sceneryData.doorData.openFlags = 0x87654321u;
    door.sceneryData.doorData.keyCode = static_cast<uint32_t>(-1);

    const geck::Pro got = proRoundTrip(door, tempPath);

    REQUIRE(got.type() == geck::Pro::OBJECT_TYPE::SCENERY);
    REQUIRE(got.objectSubtypeId() == static_cast<unsigned int>(geck::Pro::SCENERY_TYPE::DOOR));
    REQUIRE(got.header.flags == 0xA1B2C3D4u);
    REQUIRE(got.commonItemData.flagsExt == 0x0A0B0C0Du);
    REQUIRE(got.commonItemData.SID == 0xFFFFFFFFu);
    REQUIRE(got.sceneryData.materialId == 0xFFFFFFFFu);
    REQUIRE(got.sceneryData.soundId == 11);
    REQUIRE(got.sceneryData.doorData.openFlags == 0x87654321u);
    REQUIRE(got.sceneryData.doorData.keyCode == 0xFFFFFFFFu);
}

TEST_CASE("PRO scenery elevator round-trip preserves elevator fields", "[pro][roundtrip][scenery][elevator]") {
    TempFile tmpFile{ "test_pro_roundtrip_elevator", ".pro" };
    const auto& tempPath = tmpFile.path();

    geck::Pro elevator{ tempPath };
    elevator.header.PID = static_cast<int32_t>(
        (static_cast<uint32_t>(geck::Pro::OBJECT_TYPE::SCENERY) << 24) | 0x22u);
    elevator.commonItemData.flagsExt = 0x11223344u;
    elevator.commonItemData.SID = 0x55u;
    elevator.setObjectSubtypeId(static_cast<unsigned int>(geck::Pro::SCENERY_TYPE::ELEVATOR));
    elevator.sceneryData.materialId = 6;
    elevator.sceneryData.soundId = 13;
    elevator.sceneryData.elevatorData.type = static_cast<uint32_t>(-1);
    elevator.sceneryData.elevatorData.level = 2;

    const geck::Pro got = proRoundTrip(elevator, tempPath);

    REQUIRE(got.objectSubtypeId() == static_cast<unsigned int>(geck::Pro::SCENERY_TYPE::ELEVATOR));
    REQUIRE(got.commonItemData.flagsExt == 0x11223344u);
    REQUIRE(got.sceneryData.materialId == 6);
    REQUIRE(got.sceneryData.soundId == 13);
    REQUIRE(got.sceneryData.elevatorData.type == 0xFFFFFFFFu);
    REQUIRE(got.sceneryData.elevatorData.level == 2);
}

TEST_CASE("PRO scenery ladder round-trip preserves the packed dest field", "[pro][roundtrip][scenery][ladder]") {
    TempFile tmpFile{ "test_pro_roundtrip_ladder", ".pro" };
    const auto& tempPath = tmpFile.path();

    geck::Pro ladder{ tempPath };
    ladder.header.PID = static_cast<int32_t>(
        (static_cast<uint32_t>(geck::Pro::OBJECT_TYPE::SCENERY) << 24) | 0x23u);
    ladder.commonItemData.flagsExt = 0x66778899u;
    ladder.commonItemData.SID = 0xAAu;
    ladder.setObjectSubtypeId(static_cast<unsigned int>(geck::Pro::SCENERY_TYPE::LADDER_UP));
    ladder.sceneryData.materialId = 7;
    ladder.sceneryData.soundId = 15;
    ladder.sceneryData.ladderData.destinationBuiltTile = static_cast<uint32_t>(-1);

    const geck::Pro got = proRoundTrip(ladder, tempPath);

    REQUIRE(got.objectSubtypeId() == static_cast<unsigned int>(geck::Pro::SCENERY_TYPE::LADDER_UP));
    REQUIRE(got.commonItemData.flagsExt == 0x66778899u);
    REQUIRE(got.sceneryData.materialId == 7);
    REQUIRE(got.sceneryData.soundId == 15);
    REQUIRE(got.sceneryData.ladderData.destinationBuiltTile == 0xFFFFFFFFu);
}

TEST_CASE("PRO scenery generic round-trip preserves generic flags", "[pro][roundtrip][scenery][generic]") {
    TempFile tmpFile{ "test_pro_roundtrip_generic", ".pro" };
    const auto& tempPath = tmpFile.path();

    geck::Pro generic{ tempPath };
    generic.header.PID = static_cast<int32_t>(
        (static_cast<uint32_t>(geck::Pro::OBJECT_TYPE::SCENERY) << 24) | 0x24u);
    generic.commonItemData.flagsExt = 0xBBCCDDEEu;
    generic.commonItemData.SID = 0xFFu;
    generic.setObjectSubtypeId(static_cast<unsigned int>(geck::Pro::SCENERY_TYPE::GENERIC));
    generic.sceneryData.materialId = 2;
    generic.sceneryData.soundId = 8;
    generic.sceneryData.genericData.genericFlags = 0xCAFE1357u; // arbitrary distinctive value

    const geck::Pro got = proRoundTrip(generic, tempPath);

    REQUIRE(got.objectSubtypeId() == static_cast<unsigned int>(geck::Pro::SCENERY_TYPE::GENERIC));
    REQUIRE(got.commonItemData.flagsExt == 0xBBCCDDEEu);
    REQUIRE(got.sceneryData.materialId == 2);
    REQUIRE(got.sceneryData.soundId == 8);
    REQUIRE(got.sceneryData.genericData.genericFlags == 0xCAFE1357u);
}

TEST_CASE("New FISSION WALL defaults match proto_wall_init", "[pro][fission][wall][defaults]") {
    geck::Pro wall{ "wall.pro" };
    wall.header.PID = static_cast<int32_t>(geck::Pro::makePid(geck::Pro::OBJECT_TYPE::WALL, 0x1234));
    wall.header.message_id = 0x12345678u;

    wall.initializeFissionWallDefaults();

    CHECK(wall.header.PID == static_cast<int32_t>(geck::Pro::makePid(geck::Pro::OBJECT_TYPE::WALL, 0x1234)));
    CHECK(wall.header.message_id == 0x12345678u);
    CHECK(wall.header.FID == 0x03000000);
    CHECK(wall.header.light_distance == 0u);
    CHECK(wall.header.light_intensity == 0u);
    CHECK(wall.header.flags == 0u);
    CHECK(wall.commonItemData.flagsExt == static_cast<uint32_t>(geck::Pro::ExtendedWallFlags::LOOK));
    CHECK(wall.commonItemData.SID == 0xFFFFFFFFu);
    CHECK(wall.wallData.materialId == 1u);
}

TEST_CASE("New FISSION scenery defaults match native initialization", "[pro][fission][scenery][defaults]") {
    const auto makeScenery = [](geck::Pro::SCENERY_TYPE type) {
        auto pro = geck::Pro{ std::filesystem::path("test_scenery_defaults.pro") };
        pro.header.PID = static_cast<int32_t>(geck::Pro::makePid(geck::Pro::OBJECT_TYPE::SCENERY, 0x123));
        pro.header.message_id = 0x456u;
        pro.initializeFissionSceneryDefaults(type);
        return pro;
    };

    const auto commonFlags = static_cast<uint32_t>(geck::Pro::ExtendedSceneryFlags::LOOK);
    const auto canUse = static_cast<uint32_t>(geck::Pro::ExtendedSceneryFlags::CAN_USE);

    const auto generic = makeScenery(geck::Pro::SCENERY_TYPE::GENERIC);
    REQUIRE(generic.header.PID == static_cast<int32_t>(geck::Pro::makePid(geck::Pro::OBJECT_TYPE::SCENERY, 0x123)));
    REQUIRE(generic.header.message_id == 0x456u);
    REQUIRE(generic.header.FID == 0x02000000);
    REQUIRE(generic.header.light_distance == 0u);
    REQUIRE(generic.header.light_intensity == 0u);
    REQUIRE(generic.header.flags == 0u);
    REQUIRE(generic.commonItemData.flagsExt == commonFlags);
    REQUIRE(generic.commonItemData.SID == 0xFFFFFFFFu);
    REQUIRE(generic.sceneryData.materialId == 0xFFFFFFFFu);
    REQUIRE(generic.sceneryData.soundId == static_cast<uint8_t>('0'));
    REQUIRE(generic.objectSubtypeId() == static_cast<unsigned>(geck::Pro::SCENERY_TYPE::GENERIC));
    REQUIRE(generic.sceneryData.genericData.genericFlags == 0u);

    const auto door = makeScenery(geck::Pro::SCENERY_TYPE::DOOR);
    REQUIRE(door.sceneryData.doorData.openFlags == 0u);
    REQUIRE(door.sceneryData.doorData.keyCode == 0u);
    REQUIRE(door.commonItemData.flagsExt == (commonFlags | canUse));

    const auto stairs = makeScenery(geck::Pro::SCENERY_TYPE::STAIRS);
    REQUIRE(stairs.sceneryData.stairsData.destinationBuiltTile == 0xFFFFFFFFu);
    REQUIRE(stairs.sceneryData.stairsData.destinationMap == 0xFFFFFFFFu);
    REQUIRE(stairs.commonItemData.flagsExt == (commonFlags | canUse));

    const auto elevator = makeScenery(geck::Pro::SCENERY_TYPE::ELEVATOR);
    REQUIRE(elevator.sceneryData.elevatorData.type == 0xFFFFFFFFu);
    REQUIRE(elevator.sceneryData.elevatorData.level == 0xFFFFFFFFu);
    REQUIRE(elevator.commonItemData.flagsExt == (commonFlags | canUse));

    const auto ladderUp = makeScenery(geck::Pro::SCENERY_TYPE::LADDER_UP);
    REQUIRE(ladderUp.sceneryData.ladderData.destinationBuiltTile == 0xFFFFFFFFu);
    REQUIRE(ladderUp.commonItemData.flagsExt == (commonFlags | canUse));

    const auto ladderDown = makeScenery(geck::Pro::SCENERY_TYPE::LADDER_DOWN);
    REQUIRE(ladderDown.sceneryData.ladderData.destinationBuiltTile == 0xFFFFFFFFu);
    REQUIRE(ladderDown.commonItemData.flagsExt == (commonFlags | canUse));
}
