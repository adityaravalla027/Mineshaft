#include "mineshaft/game/voxel_world.hpp"

#include <cmath>
#include <cstdint>
#include <limits>
#include <vector>

#include <catch2/catch_test_macros.hpp>

TEST_CASE("Voxel world generation and greedy chunk meshing are deterministic", "[voxel][worldgen]") {
    constexpr std::uint64_t seed = 0x123456789ABCDEF0ULL;
    mineshaft::game::VoxelWorld first{seed};
    mineshaft::game::VoxelWorld second{seed};
    REQUIRE(first.generate());
    REQUIRE(second.generate());

    const auto sample_a = first.get_block(0, 63, 0);
    const auto sample_b = second.get_block(0, 63, 0);
    CHECK(sample_a == sample_b);
    CHECK(first.generated());

    const auto mesh_a = first.build_mesh();
    const auto mesh_b = second.build_mesh();
    REQUIRE_FALSE(mesh_a.empty());
    REQUIRE(mesh_a.size() == mesh_b.size());
    for (std::size_t i = 0U; i < mesh_a.size(); ++i) {
        CHECK(mesh_a[i].x == mesh_b[i].x);
        CHECK(mesh_a[i].y == mesh_b[i].y);
        CHECK(mesh_a[i].z == mesh_b[i].z);
        CHECK(std::isfinite(mesh_a[i].r));
        CHECK(std::isfinite(mesh_a[i].g));
        CHECK(std::isfinite(mesh_a[i].b));
    }
}

TEST_CASE("Voxel world edits are targetable and restorable", "[voxel][persistence]") {
    constexpr std::uint64_t seed = 0x123456789ABCDEF0ULL;
    mineshaft::game::VoxelWorld world{seed};
    REQUIRE(world.generate());

    const std::int64_t block_y = 66;
    REQUIRE(world.get_block(0, block_y, 0) == 0U);
    REQUIRE(world.set_block(0, block_y, 0, 1U));
    CHECK(world.get_block(0, block_y, 0) == 1U);

    mineshaft::BlockHit hit{};
    const mineshaft::RaycastQuery query{
        .origin = {0.5, static_cast<double>(block_y) + 2.5, 0.5},
        .direction = {0.0, -1.0, 0.0}, .max_distance = 6.0,
        .context = nullptr, .get_block = nullptr, .is_targetable = nullptr};
    REQUIRE(world.raycast(query, hit));
    CHECK(hit.x == 0);
    CHECK(hit.y == block_y);
    CHECK(hit.z == 0);

    mineshaft::game::VoxelWorld restored{seed};
    REQUIRE(restored.generate());
    REQUIRE(restored.restore_edits(world.edits()));
    CHECK(restored.get_block(0, block_y, 0) == 1U);
    CHECK_FALSE(restored.set_block(0, mineshaft::world::kWorldMaxY + 1LL, 0, 1U));
    CHECK_FALSE(restored.set_block(0, block_y, 0, 999U));
}


TEST_CASE("Voxel world rejects coordinate windows which would overflow", "[voxel][coordinates]") {
    mineshaft::game::VoxelWorld world{0x123456789ABCDEF0ULL,
        mineshaft::world::ChunkPos{std::numeric_limits<std::int64_t>::max(), 0}};
    CHECK_FALSE(world.generate());
    CHECK_FALSE(world.generated());
}
