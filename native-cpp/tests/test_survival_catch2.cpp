#include "mineshaft/game/survival.hpp"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

using mineshaft::game::Difficulty;
using mineshaft::game::SurvivalState;

TEST_CASE("Exhaustion consumes saturation before food") {
    SurvivalState state{};
    state.add_exhaustion(20.0F);
    REQUIRE(state.snapshot().saturation == 0.0F);
    REQUIRE(state.snapshot().food == 20U);
    state.add_exhaustion(4.0F);
    REQUIRE(state.snapshot().food == 19U);
}

TEST_CASE("Eating restores food and bounded saturation") {
    SurvivalState state{};
    auto snapshot = state.snapshot();
    snapshot.food = 8U;
    snapshot.saturation = 2.0F;
    REQUIRE(state.restore(snapshot));
    REQUIRE(state.eat(4U, 0.6F));
    REQUIRE(state.snapshot().food == 12U);
    REQUIRE(state.snapshot().saturation == Catch::Approx(6.8F));
    REQUIRE_FALSE(state.eat(4U, 3.0F));
}

TEST_CASE("Regeneration and starvation use deterministic tick intervals") {
    SurvivalState state{};
    auto snapshot = state.snapshot();
    snapshot.health = 10.0F;
    REQUIRE(state.restore(snapshot));
    for (int i = 0; i < 10; ++i) state.tick();
    REQUIRE(state.snapshot().health == 11.0F);

    snapshot = state.snapshot();
    snapshot.food = 0U;
    snapshot.saturation = 0.0F;
    snapshot.health = 20.0F;
    REQUIRE(state.restore(snapshot));
    for (int i = 0; i < 80; ++i) state.tick();
    REQUIRE(state.snapshot().health == 19.0F);
}

TEST_CASE("Difficulty limits starvation and peaceful mode restores resources") {
    SurvivalState state{};
    auto snapshot = state.snapshot();
    snapshot.food = 0U;
    snapshot.saturation = 0.0F;
    snapshot.health = 10.0F;
    snapshot.difficulty = Difficulty::Easy;
    REQUIRE(state.restore(snapshot));
    for (int i = 0; i < 160; ++i) state.tick();
    REQUIRE(state.snapshot().health == 10.0F);

    snapshot = state.snapshot();
    snapshot.difficulty = Difficulty::Peaceful;
    snapshot.health = 7.0F;
    REQUIRE(state.restore(snapshot));
    for (int i = 0; i < 10; ++i) state.tick();
    REQUIRE(state.snapshot().health == 8.0F);
    REQUIRE(state.snapshot().food == 20U);
}

TEST_CASE("Fall damage, death, respawn and snapshot validation") {
    SurvivalState state{};
    REQUIRE(state.apply_fall_damage(3.9F));
    REQUIRE(state.snapshot().health == 20.0F);
    REQUIRE(state.apply_fall_damage(4.0F));
    REQUIRE(state.snapshot().health == 19.0F);
    REQUIRE(state.apply_damage(40.0F));
    REQUIRE(state.snapshot().dead);
    state.respawn();
    REQUIRE_FALSE(state.snapshot().dead);
    REQUIRE(state.snapshot().health == 20.0F);

    auto invalid = state.snapshot();
    invalid.saturation = 21.0F;
    REQUIRE_FALSE(SurvivalState::valid(invalid));
    REQUIRE_FALSE(state.restore(invalid));
}
