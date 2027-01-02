#include <catch2/catch_test_macros.hpp>

#include "fission/FissionHeadArtSet.h"

#include <filesystem>
#include <string>
#include <vector>

using namespace geck::fission;

TEST_CASE("FISSION head art frames group by base name and count consecutive runtime fidgets",
    "[fission][head-art]")
{
    const std::vector<std::filesystem::path> files = {
        "art/heads/vault_docgv.frm",
        "art/heads/vault_docgf0.frm",
        "art/heads/vault_docgf1.frm",
        "art/heads/vault_docgf2.frm",
        "art/heads/vault_docgf3.frm",
        "art/heads/vault_docgn.frm",
        "art/heads/vault_docng.frm",
        "art/heads/vault_docnf0.frm",
        "art/heads/vault_docnf1.frm",
        "art/heads/vault_docnf2.frm",
        "art/heads/vault_docnb.frm",
        "art/heads/vault_docbn.frm",
        "art/heads/vault_docbf0.frm",
        "art/heads/vault_docbf1.frm",
        "art/heads/vault_docbf7.frm",
        "art/heads/vault_docbv.frm",
        "art/heads/vault_docgp.frm",
        "art/heads/vault_docnp.frm",
        "art/heads/vault_docbp.frm",
    };

    const auto parsed = parseFissionHeadFrameName("art/heads/vault_docgf3.frm");
    REQUIRE(parsed.has_value());
    CHECK(parsed->assetName == "vault_doc");
    CHECK(parsed->suffix == "gf3");
    CHECK(parsed->fidget);
    CHECK(parsed->fidgetNumber == 3);
    const auto zeroFidget = parseFissionHeadFrameName("art/heads/vault_docgf0.frm");
    REQUIRE(zeroFidget.has_value());
    CHECK(zeroFidget->fidget);
    CHECK(zeroFidget->fidgetNumber == 0);
    CHECK_FALSE(parseFissionHeadFrameName("art/heads/vault_docgf8.frm").has_value());
    CHECK_FALSE(parseFissionHeadFrameName("art/heads/vault_docgf01.frm").has_value());

    const auto set = collectFissionHeadArtSet("vault_doc", files);
    CHECK(set.complete());
    CHECK(set.lipSyncAvailable);
    CHECK(set.assetName == "vault_doc");
    CHECK(set.framePaths.size() == 19);
    CHECK(set.extraFidgetSuffixes == std::vector<std::string>{"bf7"});
    CHECK(set.goodFidgetCount == 3);
    CHECK(set.neutralFidgetCount == 2);
    CHECK(set.badFidgetCount == 1);
}

TEST_CASE("FISSION head art sets report missing required animations and optional fidget gaps",
    "[fission][head-art]")
{
    const std::vector<std::filesystem::path> files = {
        "art/heads/guardgv.frm",
        "art/heads/guardgf0.frm",
        "art/heads/guardgf1.frm",
        "art/heads/guardgf3.frm",
        "art/heads/guardgn.frm",
        "art/heads/guardng.frm",
        "art/heads/guardnf1.frm",
        // Deliberately missing optional nf0 and gf2 frames.
        "art/heads/guardnb.frm",
        "art/heads/guardbn.frm",
        "art/heads/guardbf0.frm",
        "art/heads/guardbv.frm",
        "art/heads/guardgp.frm",
        "art/heads/guardnp.frm",
        // Deliberately missing the required fixed bp frame.
    };

    const auto set = collectFissionHeadArtSet("guard", files);
    CHECK_FALSE(set.complete());
    CHECK(set.missingRequiredSuffixes == std::vector<std::string>{"bp"});
    CHECK(set.missingFidgetSuffixes == std::vector<std::string>{"gf2"});
    CHECK(set.goodFidgetCount == 1);
    CHECK(set.neutralFidgetCount == 1);
    CHECK(set.badFidgetCount == 0);
}

TEST_CASE("FISSION vanilla head sets may omit gv, bv and frame-zero fidgets",
    "[fission][head-art]")
{
    // This mirrors the vanilla sets in the mounted game data: the ordinary
    // transitions and phoneme FRMs are present, fidgets are numbered from 1,
    // and gv/bv plus gf0/nf0/bf0 are absent.
    const std::vector<std::filesystem::path> files = {
        "art/heads/vanillagn.frm",
        "art/heads/vanillang.frm",
        "art/heads/vanillanb.frm",
        "art/heads/vanillabn.frm",
        "art/heads/vanillagp.frm",
        "art/heads/vanillanp.frm",
        "art/heads/vanillabp.frm",
        "art/heads/vanillagf1.frm",
        "art/heads/vanillagf2.frm",
        "art/heads/vanillanf1.frm",
        "art/heads/vanillanf2.frm",
        "art/heads/vanillabf1.frm",
        "art/heads/vanillabf2.frm",
    };

    const auto set = collectFissionHeadArtSet("vanilla", files);
    CHECK(set.complete());
    CHECK(set.lipSyncAvailable);
    CHECK(set.missingRequiredSuffixes.empty());
    CHECK(set.framePaths.size() == 13);
    CHECK(set.goodFidgetCount == 2);
    CHECK(set.neutralFidgetCount == 2);
    CHECK(set.badFidgetCount == 2);
}

TEST_CASE("FISSION Sonora-style heads may omit all phoneme FRMs when dialogue is unvoiced",
    "[fission][head-art]")
{
    const std::vector<std::filesystem::path> files = {
        "art/heads/sonora_headgn.frm",
        "art/heads/sonora_headng.frm",
        "art/heads/sonora_headnb.frm",
        "art/heads/sonora_headbn.frm",
        "art/heads/sonora_headgf1.frm",
        "art/heads/sonora_headgf2.frm",
        "art/heads/sonora_headnf1.frm",
        "art/heads/sonora_headbf1.frm",
    };

    const auto set = collectFissionHeadArtSet("sonora_head", files);
    CHECK(set.complete());
    CHECK_FALSE(set.lipSyncAvailable);
    CHECK(set.missingRequiredSuffixes.empty());
    CHECK(set.goodFidgetCount == 2);
    CHECK(set.neutralFidgetCount == 1);
    CHECK(set.badFidgetCount == 1);
}

TEST_CASE("FISSION head art sets reject a partial phoneme animation group",
    "[fission][head-art]")
{
    const std::vector<std::filesystem::path> files = {
        "art/heads/partial_headgn.frm", "art/heads/partial_headng.frm",
        "art/heads/partial_headnb.frm", "art/heads/partial_headbn.frm",
        "art/heads/partial_headgp.frm", "art/heads/partial_headnp.frm",
        "art/heads/partial_headgf1.frm", "art/heads/partial_headnf1.frm",
        "art/heads/partial_headbf1.frm",
    };
    const auto set = collectFissionHeadArtSet("partial_head", files);
    CHECK_FALSE(set.complete());
    CHECK(set.lipSyncAvailable == false);
    CHECK(set.missingRequiredSuffixes == std::vector<std::string>{"bp"});
}

TEST_CASE("FISSION head art sets require frame zero only when a fidget group has no numbered frames",
    "[fission][head-art]")
{
    const std::vector<std::filesystem::path> files = {
        "art/heads/guardgn.frm", "art/heads/guardng.frm",
        "art/heads/guardnb.frm", "art/heads/guardbn.frm",
        "art/heads/guardgp.frm", "art/heads/guardnp.frm", "art/heads/guardbp.frm",
        "art/heads/guardgf0.frm", "art/heads/guardbf0.frm",
    };
    const auto set = collectFissionHeadArtSet("guard", files);
    CHECK_FALSE(set.complete());
    CHECK(set.missingRequiredSuffixes == std::vector<std::string>{"nf0"});
    CHECK(set.goodFidgetCount == 0);
    CHECK(set.neutralFidgetCount == 0);
    CHECK(set.badFidgetCount == 0);
}

TEST_CASE("FISSION head art sets remain usable when optional higher fidgets are sparse",
    "[fission][head-art]")
{
    const std::vector<std::filesystem::path> files = {
        "art/heads/guardgv.frm", "art/heads/guardgf0.frm", "art/heads/guardgf1.frm",
        "art/heads/guardgf3.frm", "art/heads/guardgn.frm", "art/heads/guardng.frm",
        "art/heads/guardnf0.frm", "art/heads/guardnb.frm", "art/heads/guardbn.frm",
        "art/heads/guardbf0.frm", "art/heads/guardbv.frm", "art/heads/guardgp.frm",
        "art/heads/guardnp.frm", "art/heads/guardbp.frm"
    };
    const auto set = collectFissionHeadArtSet("guard", files);
    CHECK(set.complete());
    CHECK(set.goodFidgetCount == 1);
    CHECK(set.missingFidgetSuffixes == std::vector<std::string>{"gf2"});
}

TEST_CASE("FISSION head art set discovery extracts base names from fixed and fidget animations",
    "[fission][head-art]")
{
    const std::vector<std::filesystem::path> files = {
        "heads/haroldgv.frm",
        "heads/haroldnf1.frm",
        "heads/haroldbp.frm",
        "heads/haroldgf0.frm",
        "heads/haroldgf7.frm",
        "heads/haroldgf8.frm",
        "heads/not-a-head.frm",
        "heads/gf0.frm",
    };
    const auto names = discoverFissionHeadArtSetNames(files);
    REQUIRE(names.size() == 1);
    CHECK(names.front() == "harold");
}
