#include <catch2/catch_test_macros.hpp>

#include <cstdint>

#include "fission/FissionIds.h"
#include "format/pro/Pro.h"

using geck::Pro;
using geck::fission::hashStringCi;
using geck::fission::makeProtoPid;

TEST_CASE("FISSION base hash matches case-insensitive DJB2", "[fission][ids]") {
    constexpr uint32_t expected = 0xA41FCA7A;

    CHECK(hashStringCi("examplemod:plasma_rifle") == expected);
    CHECK(hashStringCi("ExampleMod:PLASMA_RIFLE") == expected);
    CHECK(hashStringCi("") == 5381u);
}

TEST_CASE("FISSION prototype PID uses the hashed name and prototype type", "[fission][ids][proto]") {
    const uint32_t itemPid = makeProtoPid(
        "examplemod", "plasma_rifle", Pro::OBJECT_TYPE::ITEM);

    CHECK(itemPid == 0x009FCA7A);
    CHECK(makeProtoPid(
        "ExampleMod", "PLASMA_RIFLE", Pro::OBJECT_TYPE::ITEM) == itemPid);

    // The prototype type occupies the high byte; it is not part of the hash key.
    CHECK(makeProtoPid(
        "examplemod", "plasma_rifle", static_cast<Pro::OBJECT_TYPE>(1)) == 0x019FCA7A);
}

TEST_CASE("FISSION prototype PID rejects invalid inputs", "[fission][ids][proto]") {
    CHECK_THROWS(makeProtoPid("", "plasma_rifle", Pro::OBJECT_TYPE::ITEM));
    CHECK_THROWS(makeProtoPid("examplemod", "", Pro::OBJECT_TYPE::ITEM));
    CHECK_THROWS(makeProtoPid(
        "examplemod", "plasma_rifle", static_cast<Pro::OBJECT_TYPE>(6)));
}
