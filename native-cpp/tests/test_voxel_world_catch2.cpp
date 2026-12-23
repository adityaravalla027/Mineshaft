#include "mineshaft/game/voxel_world.hpp"

#include <cmath>
#include <cstdint>
#include <limits>
#include <vector>

#include <catch2/catch_approx.hpp>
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
    CHECK(world.intersects_solid_aabb(0.1, static_cast<double>(block_y) + 0.1, 0.1,
                                      0.9, static_cast<double>(block_y) + 1.8, 0.9));
    CHECK_FALSE(world.intersects_solid_aabb(0.1, static_cast<double>(block_y) + 1.0, 0.1,
                                            0.9, static_cast<double>(block_y) + 2.0, 0.9));
    REQUIRE(world.set_block(1, block_y, 0, 7U));
    CHECK_FALSE(world.intersects_solid_aabb(1.1, static_cast<double>(block_y) + 0.1, 0.1,
                                            1.9, static_cast<double>(block_y) + 0.9, 0.9));
    REQUIRE(world.set_block(6, block_y, 4, 1U));
    mineshaft::game::VoxelSweepResult horizontal{};
    REQUIRE(world.sweep_solid_aabb(4.2, static_cast<double>(block_y) + 0.1, 4.1,
                                   4.8, static_cast<double>(block_y) + 1.8, 4.9,
                                   4.0, 0.0, 2.5, horizontal));
    CHECK(horizontal.collided_x);
    CHECK(horizontal.dx == Catch::Approx(1.2));
    CHECK(horizontal.dz == Catch::Approx(2.5));
    mineshaft::game::VoxelSweepResult reverse{};
    REQUIRE(world.sweep_solid_aabb(7.2, static_cast<double>(block_y) + 0.1, 4.1,
                                   7.8, static_cast<double>(block_y) + 1.8, 4.9,
                                   -4.0, 0.0, 0.0, reverse));
    CHECK(reverse.collided_x);
    CHECK(reverse.dx == Catch::Approx(-0.2));

    mineshaft::game::VoxelSweepResult falling{};
    REQUIRE(world.sweep_solid_aabb(0.1, static_cast<double>(block_y) + 2.0, 0.1,
                                   0.9, static_cast<double>(block_y) + 3.8, 0.9,
                                   0.0, -4.0, 0.0, falling));
    CHECK(falling.collided_y);
    CHECK(falling.dy == Catch::Approx(-1.0));
    mineshaft::game::VoxelSweepResult exact_contact{};
    REQUIRE(world.sweep_solid_aabb(0.1, static_cast<double>(block_y) + 2.0, 0.1,
                                   0.9, static_cast<double>(block_y) + 3.8, 0.9,
                                   0.0, -1.0, 0.0, exact_contact));
    CHECK(exact_contact.collided_y);
    CHECK(exact_contact.dy == Catch::Approx(-1.0));

    mineshaft::game::VoxelSweepResult overlap{};
    REQUIRE(world.sweep_solid_aabb(0.1, static_cast<double>(block_y) + 0.1, 0.1,
                                   0.9, static_cast<double>(block_y) + 1.8, 0.9,
                                   1.0, 1.0, 1.0, overlap));
    CHECK(overlap.started_overlapping);
    CHECK(overlap.dx == 0.0);
    CHECK(overlap.dy == 0.0);
    CHECK(overlap.dz == 0.0);

    mineshaft::game::VoxelSweepResult edge{};
    REQUIRE(world.sweep_solid_aabb(47.2, static_cast<double>(block_y) + 0.1, 0.1,
                                   47.8, static_cast<double>(block_y) + 1.8, 0.9,
                                   1.0, 0.0, 0.0, edge));
    CHECK(edge.collided_x);
    CHECK(edge.dx == Catch::Approx(0.2));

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
