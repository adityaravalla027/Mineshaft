#include <catch2/catch_test_macros.hpp>
#include "mineshaft/core/simulation_clock.hpp"
#include "mineshaft/network/packet_header.hpp"
#include "mineshaft/world/greedy_mesher.hpp"
#include "mineshaft/world/subchunk.hpp"
#include "mineshaft/world/voxel_raycast.hpp"

#include <array>
#include <cmath>
#include <cstdint>
#include <limits>

using namespace mineshaft;

namespace {
struct TestWorld { std::array<BlockStateId, 16> cells{}; };
BlockStateId get_block(const void* context, std::int64_t x, std::int64_t y, std::int64_t z) noexcept {
    const auto& world = *static_cast<const TestWorld*>(context);
    if (y != 0 || z != 0 || x < 0 || x >= static_cast<std::int64_t>(world.cells.size())) return 0U;
    return world.cells[static_cast<std::size_t>(x)];
}
struct GridWorld { std::array<BlockStateId, 64> cells{}; };
BlockStateId get_grid_block(const void* context, std::int64_t x, std::int64_t y, std::int64_t z) noexcept {
    const auto& world = *static_cast<const GridWorld*>(context);
    if (x < 0 || y < 0 || z < 0 || x >= 4 || y >= 4 || z >= 4) return 0U;
    return world.cells[static_cast<std::size_t>(x + 4 * (y + 4 * z))];
}
bool targetable(BlockStateId id) noexcept { return id != 0U; }
std::array<BlockMaterial, 2> stone_materials() {
    std::array<BlockMaterial, 2> materials{};
    materials[1] = BlockMaterial{{1U, 2U, 3U}, RenderPass::Opaque,
        static_cast<std::uint8_t>(MaterialRenderable | MaterialOccludes)};
    return materials;
}
}

TEST_CASE("SubChunk palette promotion preserves state IDs", "[subchunk]") {
    SubChunkPool pool;
    SubChunk chunk{pool};
    REQUIRE(chunk.bits_per_entry() == 0U);
    REQUIRE(chunk.set(10U, 1U));
    REQUIRE(chunk.bits_per_entry() == 4U);
    for (std::uint32_t i = 2U; i <= 15U; ++i) { const bool changed = chunk.set(i, static_cast<BlockStateId>(i)); (void)changed; }
    REQUIRE(chunk.bits_per_entry() == 4U);
    const bool changed = chunk.set(17U, 17U);
    (void)changed;
    REQUIRE(chunk.bits_per_entry() == 8U);
    REQUIRE(chunk.get(17U) == 17U);
}

TEST_CASE("SubChunk switches to 16-bit direct after 256 palette entries", "[subchunk]") {
    SubChunkPool pool;
    SubChunk chunk{pool};
    for (std::uint32_t i = 0U; i < 257U; ++i) { const bool changed = chunk.set(i, static_cast<BlockStateId>(i)); (void)changed; }
    REQUIRE(chunk.bits_per_entry() == 16U);
    REQUIRE(chunk.get(256U) == 256U);
}

TEST_CASE("64-bit greedy mesher merges a pair of same-material voxels", "[mesher]") {
    auto materials = stone_materials();
    ChunkSnapshot18 snapshot{};
    snapshot.at(1U, 1U, 1U) = VoxelCell{1U, 0xF0U, 0U};
    snapshot.at(2U, 1U, 1U) = VoxelCell{1U, 0xF0U, 0U};
    const auto mesh = BinaryGreedyMesher::build(snapshot, materials);
    REQUIRE(mesh.pass(RenderPass::Opaque).vertices.size() == 24U);
    REQUIRE(mesh.pass(RenderPass::Opaque).indices.size() == 36U);
}

TEST_CASE("Greedy mesher reads the 18-cubed neighbour halo", "[mesher]") {
    auto materials = stone_materials();
    ChunkSnapshot18 snapshot{};
    snapshot.at(16U, 1U, 1U) = VoxelCell{1U, 0xF0U, 0U};
    snapshot.at(17U, 1U, 1U) = VoxelCell{1U, 0xF0U, 0U};
    const auto mesh = BinaryGreedyMesher::build(snapshot, materials);
    REQUIRE(mesh.pass(RenderPass::Opaque).vertices.size() == 20U);
}

TEST_CASE("Amanatides-Woo DDA returns the first entered cell and face", "[raycast]") {
    TestWorld world{};
    world.cells[3U] = 11U;
    RaycastQuery query{
        .origin = {0.5, 0.5, 0.5}, .direction = {1.0, 0.0, 0.0}, .max_distance = 8.0,
        .context = &world, .get_block = get_block, .is_targetable = targetable,
    };
    BlockHit hit{};
    REQUIRE(raycast_voxels(query, hit));
    CHECK(hit.x == 3);
    CHECK(hit.state == 11U);
    CHECK(hit.entered_face == HitFace::NegativeX);
    CHECK(std::abs(hit.distance - 2.5) < 1.0e-9);
}

TEST_CASE("DDA corner ties advance all axes with stable face priority", "[raycast]") {
    GridWorld world{};
    world.cells[1U + 4U * (1U + 4U * 1U)] = 6U;
    RaycastQuery query{
        .origin = {0.5, 0.5, 0.5}, .direction = {1.0, 1.0, 1.0}, .max_distance = 4.0,
        .context = &world, .get_block = get_grid_block, .is_targetable = targetable,
    };
    BlockHit hit{};
    REQUIRE(raycast_voxels(query, hit));
    CHECK(hit.x == 1);
    CHECK(hit.y == 1);
    CHECK(hit.z == 1);
    CHECK(hit.entered_face == HitFace::NegativeX);

    world.cells.fill(0U);
    world.cells[1U] = 6U; // (1,0,0): only touched at the diagonal corner.
    CHECK_FALSE(raycast_voxels(query, hit));
}

TEST_CASE("Greedy mesher separates adjacent faces with different lighting", "[mesher]") {
    auto materials = stone_materials();
    ChunkSnapshot18 snapshot{};
    snapshot.at(1U, 1U, 1U) = VoxelCell{1U, 0xF0U, 0U};
    snapshot.at(2U, 1U, 1U) = VoxelCell{1U, 0xE0U, 0U};
    const auto mesh = BinaryGreedyMesher::build(snapshot, materials);
    REQUIRE(mesh.pass(RenderPass::Opaque).vertices.size() == 40U);
}

TEST_CASE("Fixed simulation clock is exactly 20Hz", "[clock]") {
    FixedStepClock clock;
    std::uint32_t count = 0U;
    const auto result = clock.advance(0.1, [&count](double) { ++count; });
    REQUIRE(result.steps == 2U);
    REQUIRE(count == 2U);
    REQUIRE(clock.tick() == 2U);
}


TEST_CASE("Core state and packet records satisfy the wire ABI", "[abi]") {
    using mineshaft::BlockState;
    using mineshaft::network::PacketHeader;
    REQUIRE(sizeof(BlockState) == 2U);
    REQUIRE(sizeof(PackedVertex) == 8U);
    REQUIRE(sizeof(PacketHeader) == 24U);
    REQUIRE(sizeof(ChunkSnapshot18) == 23360U);
}

TEST_CASE("Palette promotion to direct mode retains all written IDs", "[subchunk]") {
    SubChunkPool pool;
    SubChunk chunk{pool};
    for (std::uint32_t i = 0U; i < 257U; ++i) {
        const bool changed = chunk.set(i, static_cast<BlockStateId>(i));
        (void)changed;
    }
    REQUIRE(chunk.bits_per_entry() == 16U);
    CHECK(chunk.get(0U) == 0U);
    CHECK(chunk.get(15U) == 15U);
    CHECK(chunk.get(128U) == 128U);
    CHECK(chunk.get(256U) == 256U);
}



TEST_CASE("SubChunk compaction narrows an overgrown palette", "[subchunk][compaction]") {
    SubChunkPool pool;
    SubChunk chunk{pool, 1U};
    for (std::uint32_t i = 0U; i < kSubChunkVoxelCount; ++i) {
        const bool changed = chunk.set(i, static_cast<BlockStateId>(i == 16U ? 17U : (i % 16U) + 1U));
        (void)changed;
    }
    REQUIRE(chunk.bits_per_entry() == 8U);
    REQUIRE(chunk.palette_size() == 17U);
    REQUIRE(chunk.set(16U, 1U)); // The 17th state was deliberately used at one cell only.
    REQUIRE(chunk.compact());
    CHECK(chunk.bits_per_entry() == 4U);
    CHECK(chunk.palette_size() == 16U);
    for (std::uint32_t i = 0U; i < kSubChunkVoxelCount; ++i) {
        const auto expected = static_cast<BlockStateId>(i == 16U ? 1U : (i % 16U) + 1U);
        CHECK(chunk.get(i) == expected);
    }
}

TEST_CASE("SubChunk compaction handles direct and uniform representations", "[subchunk][compaction]") {
    SubChunkPool pool;
    SubChunk direct{pool};
    for (std::uint32_t i = 0U; i < 257U; ++i) {
        const bool changed = direct.set(i, static_cast<BlockStateId>(i));
        (void)changed;
    }
    REQUIRE(direct.bits_per_entry() == 16U);
    CHECK_FALSE(direct.compact());
    REQUIRE(direct.set(256U, 0U));
    REQUIRE(direct.compact());
    CHECK(direct.bits_per_entry() == 8U);
    CHECK(direct.get(255U) == 255U);

    for (std::uint32_t i = 0U; i < kSubChunkVoxelCount; ++i) {
        const bool changed = direct.set(i, 7U);
        (void)changed;
    }
    REQUIRE(direct.compact());
    CHECK(direct.bits_per_entry() == 0U);
    CHECK(direct.payload_bytes() == 0U);
    CHECK(direct.get(4095U) == 7U);
}
