#include <catch2/catch_test_macros.hpp>

#include "mineshaft/lighting/reference_lighting.hpp"
#include "mineshaft/world/greedy_mesher.hpp"

using namespace mineshaft;
using namespace mineshaft::lighting;

TEST_CASE("Reference light solver propagates independent sky and block channels", "[lighting][reference]") {
    LightInput input{};
    input.incoming_sky.fill(15U);
    input.materials[LightVolume::index(7U, 8U, 8U)].block_emission = 15U;

    LightVolume output{};
    REQUIRE(solve_reference_light(input, output));
    CHECK(output.at(7U, 0U, 8U).sky() == 15U);
    CHECK(output.at(7U, 8U, 8U).block() == 15U);
    CHECK(output.at(8U, 8U, 8U).block() == 14U);
}

TEST_CASE("Opaque materials stop skylight and blocklight propagation", "[lighting][reference]") {
    LightInput input{};
    input.incoming_sky.fill(15U);
    const std::uint32_t emitter = LightVolume::index(7U, 8U, 8U);
    input.materials[emitter].block_emission = 15U;
    for (std::uint32_t z = 0U; z < 16U; ++z) {
        for (std::uint32_t y = 0U; y < 16U; ++y) {
            input.materials[LightVolume::index(8U, y, z)].opacity = 15U;
        }
    }

    LightVolume output{};
    REQUIRE(solve_reference_light(input, output));
    CHECK(output.at(9U, 8U, 8U).block() == 0U);
    CHECK(output.at(7U, 7U, 8U).sky() == 15U);
    CHECK(output.at(7U, 8U, 8U).sky() == 15U);
}

TEST_CASE("Light output updates only the 16-cubed padded snapshot interior", "[lighting][snapshot]") {
    LightInput input{};
    input.materials[LightVolume::index(2U, 3U, 4U)].block_emission = 15U;
    LightVolume light{};
    REQUIRE(solve_reference_light(input, light));

    mineshaft::ChunkSnapshot18 snapshot{};
    snapshot.at(3U, 4U, 5U).state_id = 123U;
    snapshot.at(3U, 4U, 5U).packed_ao_flags = 2U;
    snapshot.at(0U, 0U, 0U).packed_light = 0xA5U;
    apply_to_snapshot(light, snapshot);

    CHECK(snapshot.at(3U, 4U, 5U).packed_light == LightChannels::encode(0U, 15U).packed);
    CHECK(snapshot.at(3U, 4U, 5U).state_id == 123U);
    CHECK(snapshot.at(3U, 4U, 5U).packed_ao_flags == 2U);
    CHECK(snapshot.at(0U, 0U, 0U).packed_light == 0xA5U);
}

TEST_CASE("Reference light solver rejects values outside the nibble range", "[lighting][validation]") {
    LightInput input{};
    input.materials[0U].opacity = 16U;
    LightVolume output{};
    output.packed.fill(0xA5U);

    CHECK_FALSE(solve_reference_light(input, output));
    CHECK(output.packed[0U] == 0xA5U);
    CHECK(output.packed.back() == 0xA5U);
}
