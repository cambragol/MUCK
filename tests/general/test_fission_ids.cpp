#include <catch2/catch_test_macros.hpp>

#include <cstdint>

#include "fission/FissionIds.h"

using geck::Pro;
using namespace geck::fission;

TEST_CASE("FISSION base hash and prototype PIDs match the engine", "[fission][ids][proto]")
{
    constexpr uint32_t expectedHash = 0xA41FCA7A;

    CHECK(hashStringCi("examplemod:plasma_rifle") == expectedHash);
    CHECK_FALSE(isModProtoPid(Pro::makePid(Pro::OBJECT_TYPE::ITEM, MOD_PROTO_START - 1)));
    CHECK(isModProtoPid(Pro::makePid(Pro::OBJECT_TYPE::ITEM, MOD_PROTO_START)));
    CHECK(isModProtoPid(Pro::makePid(Pro::OBJECT_TYPE::ITEM, MOD_PROTO_MAX)));
    CHECK(hashStringCi("ExampleMod:PLASMA_RIFLE") == expectedHash);
    CHECK(hashStringCi("") == 5381u);

    const uint32_t itemPid = makeProtoPid(
        "examplemod", "plasma_rifle", Pro::OBJECT_TYPE::ITEM);

    CHECK(itemPid == 0x009FCA7A);
    CHECK(makeProtoPid(
        "ExampleMod", "PLASMA_RIFLE", Pro::OBJECT_TYPE::ITEM) == itemPid);
    CHECK(makeProtoPid(
        "examplemod", "plasma_rifle", Pro::OBJECT_TYPE::CRITTER) == 0x019FCA7A);
    CHECK(makeProtoPid(
        "examplemod", "plasma_rifle", Pro::OBJECT_TYPE::MISC) == 0x059FCA7A);

    CHECK_THROWS(makeProtoPid("", "plasma_rifle", Pro::OBJECT_TYPE::ITEM));
    CHECK_THROWS(makeProtoPid("examplemod", "", Pro::OBJECT_TYPE::ITEM));
    CHECK_THROWS(makeProtoPid(
        "examplemod", "plasma_rifle", static_cast<Pro::OBJECT_TYPE>(6)));
}

TEST_CASE("FISSION message block allocation matches each reserved range", "[fission][ids][messages]")
{
    CHECK(makeMessageBlockBaseId(MessageBlockType::MAP, "examplemod", "maps") == 351400);
    CHECK(makeMessageBlockBaseId(MessageBlockType::WORLD_MAP, "examplemod", "worldmap") == 728500);
    CHECK(makeMessageBlockBaseId(MessageBlockType::PROTO, "examplemod", "items") == 974000);
    CHECK(makeMessageBlockBaseId(MessageBlockType::PIPBOY, "examplemod", "holodisk") == 164800);
    CHECK(makeMessageBlockBaseId(MessageBlockType::COMBAT, "examplemod", "combat") == 809000);
    CHECK(makeMessageBlockBaseId(MessageBlockType::COMBAT_AI, "examplemod", "combatai") == 631000);
    CHECK(makeMessageBlockBaseId(MessageBlockType::QUESTS, "examplemod", "quests") == 120000);
    CHECK(makeMessageBlockBaseId(MessageBlockType::AREA, "examplemod", "areas") == 884271);

    CHECK(makeMessageBlockBaseId(
        MessageBlockType::PROTO, "ExampleMod", "ITEMS") == 974000);
    CHECK(makeMessageBlockBaseId(
        static_cast<MessageBlockType>(99), "examplemod", "unknown") == 0);
}

TEST_CASE("FISSION GVAR, combat AI, party and elevator IDs match their allocators", "[fission][ids]")
{
    CHECK(makeGvarIndex("examplemod", "global_flag_01") == 7957);
    CHECK(makeGvarIndex("ExampleMod", "GLOBAL_FLAG_01") == 7957);
    CHECK(makeGvarIndex("examplemod", "global-flag_01") == 5142);

    CHECK(makeCombatAiPacketNumber("examplemod", "human_combat") == 7609);
    CHECK(makeCombatAiPacketNumber("ExampleMod", "HUMAN_COMBAT") == 7609);

    CHECK(makePartyMemberStableId("examplemod", "companion_01") == 0x77A2A70F);
    CHECK(makePartyMemberStableId("ExampleMod", "COMPANION_01") == 0x77A2A70F);

    CHECK(makeElevatorId("examplemod", "main_elevator") == 0x53BB9DF1);
    CHECK(makeElevatorId("ExampleMod", "MAIN_ELEVATOR") == 0x53BB9DF1);
}

TEST_CASE("FISSION Pip-Boy quest slots and namespaces are stable", "[fission][ids][pipboy]")
{
    CHECK(makeQuestSlot("examplemod", 7) == 746);
    CHECK(makeQuestSlot("ExampleMod", 7) == 746);
    CHECK(makeQuestModNamespace("data/quests_examplemod.txt") == 0xE3A045F5);
    CHECK(makeQuestModNamespace("DATA/QUESTS_EXAMPLEMOD.TXT") == 0xE3A045F5);
}

TEST_CASE("FISSION world-map namespaces and slots match their ranges", "[fission][ids][worldmap]")
{
    const uint32_t modNamespace = 0xB8601096;

    CHECK(makeWorldMapModNamespace("data/worldmap_examplemod.txt") == modNamespace);
    CHECK(makeWorldMapModNamespace("DATA/WORLDMAP_EXAMPLEMOD.TXT") == modNamespace);

    CHECK(makeWorldMapSlot("desert", modNamespace, 2) == 649);
    CHECK(makeWorldMapSlot("DESERT", modNamespace, 2) == 649);
    CHECK(makeEncounterTableSlot("random", modNamespace, 3) == 1620);
    CHECK(makeNamedEncounterSlot("bandits", modNamespace, 1) == 1366);
    CHECK(makeNamedEncounterLookupSlot("bandits", modNamespace) == 1769);
    CHECK(makeAreaSlot("Vault City", modNamespace, 4) == 3393);
}

TEST_CASE("FISSION art and script indices use their separate base-36 algorithms", "[fission][ids][assets]")
{
    CHECK(makeArtIndex("plasma_rifle") == 6770);
    CHECK(makeArtIndex("PLASMA_RIFLE") == 6770);

    CHECK(makeScriptIndex("my_mod_script", 1234) == 1515);
    CHECK(makeScriptIndex("MY_MOD_SCRIPT", 1234) == 1515);
    CHECK_THROWS(makeScriptIndex("script", 4096));
}
