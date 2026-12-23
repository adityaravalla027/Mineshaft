#include "mineshaft/game/mining.hpp"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <limits>

using namespace mineshaft::game;

TEST_CASE("Mining profiles define hardness and harvest tiers") {
    float hardness = 0.0F;
    MiningToolTier tier = MiningToolTier::Hand;
    bool requires_tool = false;
    REQUIRE(mining_profile(1U, hardness, tier, requires_tool));
    CHECK(hardness == Catch::Approx(1.5F));
    CHECK(tier == MiningToolTier::Wood);
    CHECK(requires_tool);
    REQUIRE(mining_profile(2U, hardness, tier, requires_tool));
    CHECK(hardness == Catch::Approx(0.5F));
    CHECK(tier == MiningToolTier::Hand);
    CHECK_FALSE(requires_tool);
    CHECK_FALSE(mining_profile(7U, hardness, tier, requires_tool));
}

TEST_CASE("Mining progress accumulates and completes deterministically") {
    MiningController mining;
    const MiningTarget dirt{0, 64, 0, 2U};
    CHECK(mining.update(true, true, dirt, {}, 0.25) == MiningEvent::Progressing);
    CHECK(mining.update(true, true, dirt, {}, 0.25) == MiningEvent::Progressing);
    CHECK(mining.update(true, true, dirt, {}, 0.25) == MiningEvent::BlockBroken);
    CHECK(mining.snapshot().harvestable);
    CHECK(mining.snapshot().damage_stage == 9U);
}

TEST_CASE("Wrong mining tier breaks stone without harvest") {
    MiningController mining;
    const MiningTarget stone{2, 12, -3, 1U};
    CHECK(mining.update(true, true, stone, {}, 0.25) == MiningEvent::Progressing);
    CHECK_FALSE(mining.snapshot().harvestable);
    const float slow_progress = mining.snapshot().progress;
    const MiningTool wood{MiningToolTier::Wood, 2.0F};
    CHECK(mining.update(true, true, stone, wood, 0.25) == MiningEvent::Progressing);
    CHECK(mining.snapshot().harvestable);
    CHECK(mining.snapshot().progress > slow_progress);
}

TEST_CASE("Mining target changes and release clear prior progress") {
    MiningController mining;
    CHECK(mining.update(true, true, {0, 0, 0, 2U}, {}, 0.1) == MiningEvent::Progressing);
    CHECK(mining.update(true, true, {1, 0, 0, 2U}, {}, 0.01) == MiningEvent::Progressing);
    CHECK(mining.snapshot().target.x == 1);
    CHECK(mining.snapshot().progress < 0.02F);
    CHECK(mining.update(false, false, {}, {}, 0.01) == MiningEvent::Inactive);
    CHECK_FALSE(mining.snapshot().active);
    CHECK(mining.snapshot().progress == 0.0F);
}

TEST_CASE("Unbreakable targets and malformed delta times are safe") {
    MiningController mining;
    CHECK(mining.update(true, true, {0, 0, 0, 7U}, {}, 0.1) == MiningEvent::Unbreakable);
    CHECK(mining.update(true, true, {0, 0, 0, 2U}, {},
                        std::numeric_limits<double>::quiet_NaN()) == MiningEvent::Inactive);
}
