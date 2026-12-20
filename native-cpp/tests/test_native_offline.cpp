#include "mineshaft/core/simulation_clock.hpp"
#include "mineshaft/core/world_origin.hpp"
#include "mineshaft/generation/seed.hpp"
#include "mineshaft/generation/job_scheduler.hpp"
#include "mineshaft/lighting/reference_lighting.hpp"
#include "mineshaft/persistence/region_codec.hpp"
#include "mineshaft/persistence/region_file.hpp"
#include "mineshaft/persistence/world_manifest.hpp"
#include "mineshaft/generation/terrain_generator.hpp"
#include "mineshaft/game/game_runtime.hpp"
#include "mineshaft/render/staging_ring.hpp"
#include "mineshaft/network/packet_header.hpp"
#include "mineshaft/world/coordinates.hpp"
#include "mineshaft/world/chunk_column.hpp"
#include "mineshaft/world/stable_hash.hpp"
#include "mineshaft/world/greedy_mesher.hpp"
#include "mineshaft/world/neighborhood_snapshot.hpp"
#include "mineshaft/world/subchunk.hpp"
#include "mineshaft/world/voxel_raycast.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <chrono>
#include <future>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <stdexcept>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <queue>
#include <random>
#include <string_view>
#include <thread>
#ifndef _WIN32
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif

using namespace mineshaft;
using namespace mineshaft::network;

namespace {
int failures = 0;
int checks = 0;

void check(bool condition, std::string_view name) {
    ++checks;
    if (condition) {
        std::cout << "[PASS] " << name << '\n';
    } else {
        std::cerr << "[FAIL] " << name << '\n';
        ++failures;
    }
}

struct TestWorld { std::array<BlockStateId, 64> cells{}; };
BlockStateId get_block(const void* context, std::int64_t x, std::int64_t y, std::int64_t z) noexcept {
    const auto& world = *static_cast<const TestWorld*>(context);
    if (y != 0 || z != 0 || x < 0 || x >= static_cast<std::int64_t>(world.cells.size())) return 0U;
    return world.cells[static_cast<std::size_t>(x)];
}
bool targetable(BlockStateId state) noexcept { return state != 0U; }

BlockStateId read_local_block(const mineshaft::world::ChunkColumn& column,
                              std::uint32_t x, std::uint32_t z,
                              std::int32_t world_y) {
    const auto offset = static_cast<std::uint32_t>(world_y - mineshaft::world::kWorldMinY);
    const auto section_y = static_cast<std::uint8_t>(offset / 16U);
    const auto local_y = offset % 16U;
    const auto* section = column.section(section_y);
    if (section == nullptr) return 0U;
    return section->get(SubChunk::index_of(x, local_y, z));
}
}

int main() {
    check(sizeof(SubChunk) == 64U && alignof(SubChunk) == 64U, "SubChunk handle ABI is 64 bytes, 64-byte aligned");
    check(sizeof(BlockState) == 2U, "BlockState is canonical uint16 state ID");
    check(sizeof(PackedVertex) == 8U, "PackedVertex is exactly 8 bytes");
    check(sizeof(PacketHeader) == 24U, "PacketHeader is exactly 24 bytes");

    game::GameRuntime game_a{0x123456789ABCDEF0ULL};
    game::GameRuntime game_b{0x123456789ABCDEF0ULL};
    const auto game_sample_a = game_a.sample(-17, 29);
    const auto game_sample_b = game_b.sample(-17, 29);
    check(game_sample_a.surface_y == game_sample_b.surface_y && game_sample_a.biome == game_sample_b.biome,
          "native game runtime terrain sampling is deterministic for a fixed seed");
    const auto initial_player = game_a.player();
    game::GameInput move_input{};
    move_input.move_forward = 1.0F;
    game_a.update(move_input, 0.05);
    check(game_a.player().z < initial_player.z && std::isfinite(game_a.player().y),
          "native player runtime advances forward movement with bounded fixed-step input");
    const double pre_jump_y = game_a.player().y;
    move_input = {};
    move_input.jump = true;
    game_a.update(move_input, 0.05);
    check(game_a.player().y > pre_jump_y && !game_a.player().grounded,
          "native player runtime applies a jump impulse and airborne gravity");
    const auto terrain_mesh = game_b.build_terrain_mesh(0, 0, 2U);
    bool finite_mesh = !terrain_mesh.empty();
    for (const auto& vertex : terrain_mesh) {
        if (!std::isfinite(vertex.x) || !std::isfinite(vertex.y) || !std::isfinite(vertex.z) ||
            !std::isfinite(vertex.r) || !std::isfinite(vertex.g) || !std::isfinite(vertex.b)) {
            finite_mesh = false;
            break;
        }
    }
    check(finite_mesh && terrain_mesh.size() >= 4U * 6U,
          "native runtime emits a finite biome-coloured triangle terrain mesh");
    check(game_a.world_seed() == 0x123456789ABCDEF0ULL,
          "native runtime retains the persistent world seed");

    SubChunkPool pool;
    SubChunk voxels{pool};
    check(voxels.get(0U) == 0U && voxels.bits_per_entry() == 0U, "new subchunk is one 0-bit air palette entry");
    const bool first_change = voxels.set(7U, 1U);
    (void)first_change;
    check(voxels.get(7U) == 1U && voxels.get(8U) == 0U && voxels.bits_per_entry() == 4U,
          "first distinct state promotes uniform storage to 4-bit palette");
    for (std::uint32_t state = 2U; state <= 15U; ++state) { const bool changed = voxels.set(state, static_cast<BlockStateId>(state)); (void)changed; }
    check(voxels.bits_per_entry() == 4U && voxels.palette_size() == 16U, "16 palette entries fit the 4-bit representation");
    const bool preserved_4_to_8 = voxels.get(2U) == 2U && voxels.get(7U) == 7U && voxels.get(15U) == 15U;
    check(preserved_4_to_8, "4-bit palette values survive writes before promotion");
    const bool seventeenth_change = voxels.set(17U, 17U);
    (void)seventeenth_change;
    check(voxels.bits_per_entry() == 8U && voxels.get(17U) == 17U, "17th state promotes storage to 8-bit palette");
    check(voxels.get(2U) == 2U && voxels.get(7U) == 7U && voxels.get(15U) == 15U,
          "4-to-8 bit promotion preserves all existing voxel values");

    SubChunk direct{pool};
    for (std::uint32_t i = 0U; i < 257U; ++i) { const bool changed = direct.set(i, static_cast<BlockStateId>(i)); (void)changed; }
    check(direct.bits_per_entry() == 16U && direct.get(256U) == 256U, "257th unique state promotes to direct 16-bit storage");
    check(direct.total_logical_bytes() == 8256U, "direct mode uses 64-byte handle plus 8192-byte voxel payload");
    check(direct.get(0U) == 0U && direct.get(15U) == 15U && direct.get(256U) == 256U,
          "8-to-16 bit promotion preserves canonical state IDs");

    SubChunk randomized{pool};
    std::array<BlockStateId, kSubChunkVoxelCount> reference{};
    std::mt19937_64 rng{0x4D494E4553484146ULL};
    for (std::uint32_t operation = 0U; operation < 20000U; ++operation) {
        const auto index = static_cast<std::uint32_t>(rng() % kSubChunkVoxelCount);
        const auto value = static_cast<BlockStateId>(rng() % 350U);
        const bool changed = randomized.set(index, value);
        (void)changed;
        reference[index] = value;
    }
    bool matches_reference = true;
    for (std::uint32_t i = 0U; i < kSubChunkVoxelCount; ++i) {
        if (randomized.get(i) != reference[i]) { matches_reference = false; break; }
    }
    check(matches_reference, "20,000 deterministic random palette writes match uint16 reference storage");
    check(!randomized.compact() && randomized.bits_per_entry() == 16U,
          "palette compaction leaves direct storage unchanged when more than 256 states are live");

    SubChunk compact_to_4{pool, 1U};
    for (std::uint32_t i = 0U; i < kSubChunkVoxelCount; ++i) {
        const bool changed = compact_to_4.set(i, static_cast<BlockStateId>(i == 16U ? 17U : (i % 16U) + 1U));
        (void)changed;
    }
    const bool removed_seventeenth = compact_to_4.set(16U, 1U);
    const auto revision_before_4 = compact_to_4.revision();
    const bool compacted_8_to_4 = removed_seventeenth && compact_to_4.bits_per_entry() == 8U
        && compact_to_4.palette_size() == 17U && compact_to_4.compact();
    bool compacted_4_values_match = compacted_8_to_4 && compact_to_4.bits_per_entry() == 4U
        && compact_to_4.palette_size() == 16U && compact_to_4.revision() == revision_before_4 + 1U;
    for (std::uint32_t i = 0U; i < kSubChunkVoxelCount && compacted_4_values_match; ++i) {
        const auto expected = i == 16U ? 1U : static_cast<unsigned int>((i % 16U) + 1U);
        if (compact_to_4.get(i) != expected) compacted_4_values_match = false;
    }
    check(compacted_4_values_match, "palette compaction shrinks 17 live states to a 16-entry 4-bit palette");

    SubChunk compact_direct{pool};
    for (std::uint32_t i = 0U; i < 257U; ++i) {
        const bool changed = compact_direct.set(i, static_cast<BlockStateId>(i));
        (void)changed;
    }
    const bool direct_retains_width = compact_direct.bits_per_entry() == 16U
        && !compact_direct.compact() && compact_direct.bits_per_entry() == 16U;
    const bool removed_one_state = compact_direct.set(256U, 0U);
    const bool direct_to_8 = removed_one_state && compact_direct.compact()
        && compact_direct.bits_per_entry() == 8U && compact_direct.palette_size() == 256U
        && compact_direct.get(255U) == 255U && compact_direct.get(256U) == 0U;
    check(direct_retains_width && direct_to_8,
          "direct 16-bit storage compacts to 8-bit palette after live states fall to 256");

    SubChunk compact_uniform{pool};
    for (std::uint32_t i = 0U; i < kSubChunkVoxelCount; ++i) {
        const bool changed = compact_uniform.set(i, 7U);
        (void)changed;
    }
    check(compact_uniform.bits_per_entry() == 4U && compact_uniform.compact()
          && compact_uniform.bits_per_entry() == 0U && compact_uniform.palette_size() == 1U
          && compact_uniform.payload_bytes() == 0U && compact_uniform.get(4095U) == 7U,
          "palette compaction returns a uniform sub-chunk to zero-payload storage");

    PackedVertex packed = PackedVertex::encode(16U, 15U, 14U, Face::NegativeZ, 3U, 2U, 15U, 9U, 65530U, 0xA55AU);
    check(packed.x() == 16U && packed.y() == 15U && packed.z() == 14U, "PackedVertex position fields round trip");
    check(packed.face() == Face::NegativeZ && packed.uv_corner() == 3U && packed.ao() == 2U,
          "PackedVertex face/UV/AO fields round trip");
    check(packed.sky_light() == 15U && packed.block_light() == 9U && packed.texture_layer() == 65530U,
          "PackedVertex light and texture fields round trip");
    check(packed.flags() == 0xA55AU && packed.reserved() == 0U, "PackedVertex flags and reserved bits round trip");

    std::array<BlockMaterial, 2> materials{};
    materials[1] = BlockMaterial{{1U, 2U, 3U}, RenderPass::Opaque,
        static_cast<std::uint8_t>(MaterialRenderable | MaterialOccludes)};
    ChunkSnapshot18 one_cube{};
    one_cube.at(1U, 1U, 1U) = VoxelCell{1U, 0xF0U, 0U};
    const auto cube_mesh = BinaryGreedyMesher::build(one_cube, materials);
    check(cube_mesh.pass(RenderPass::Opaque).vertices.size() == 24U,
          "single voxel produces six greedy quads (24 vertices)");
    check(cube_mesh.pass(RenderPass::Opaque).indices.size() == 36U,
          "single voxel produces 36 triangle indices");

    ChunkSnapshot18 two_cubes{};
    two_cubes.at(1U, 1U, 1U) = VoxelCell{1U, 0xF0U, 0U};
    two_cubes.at(2U, 1U, 1U) = VoxelCell{1U, 0xF0U, 0U};
    const auto joined_mesh = BinaryGreedyMesher::build(two_cubes, materials);
    check(joined_mesh.pass(RenderPass::Opaque).vertices.size() == 24U,
          "adjacent equal voxels merge to six exterior quads and cull shared face");

    ChunkSnapshot18 border_cube{};
    border_cube.at(16U, 1U, 1U) = VoxelCell{1U, 0xF0U, 0U};
    border_cube.at(17U, 1U, 1U) = VoxelCell{1U, 0xF0U, 0U};
    const auto border_mesh = BinaryGreedyMesher::build(border_cube, materials);
    check(border_mesh.pass(RenderPass::Opaque).vertices.size() == 20U,
          "18-cubed neighbour halo removes a boundary face");

    bool all_six_halos = true;
    const std::array<std::array<std::uint32_t, 6>, 6> halo_cases{{
        {{16U, 1U, 1U, 17U, 1U, 1U}}, {{1U, 1U, 1U, 0U, 1U, 1U}},
        {{1U, 16U, 1U, 1U, 17U, 1U}}, {{1U, 1U, 1U, 1U, 0U, 1U}},
        {{1U, 1U, 16U, 1U, 1U, 17U}}, {{1U, 1U, 1U, 1U, 1U, 0U}},
    }};
    for (const auto& item : halo_cases) {
        ChunkSnapshot18 halo{};
        halo.at(item[0], item[1], item[2]) = VoxelCell{1U, 0xF0U, 0U};
        halo.at(item[3], item[4], item[5]) = VoxelCell{1U, 0xF0U, 0U};
        const auto output = BinaryGreedyMesher::build(halo, materials);
        if (output.pass(RenderPass::Opaque).vertices.size() != 20U) all_six_halos = false;
    }
    check(all_six_halos, "neighbour halo suppresses faces on all six sub-chunk boundaries");

    std::array<BlockMaterial, 3> pass_materials{};
    pass_materials[1] = materials[1];
    pass_materials[2] = BlockMaterial{{4U, 5U, 6U}, RenderPass::Cutout,
        static_cast<std::uint8_t>(MaterialRenderable)};
    ChunkSnapshot18 cutout_snapshot{};
    cutout_snapshot.at(1U, 1U, 1U) = VoxelCell{2U, 0xF0U, 0U};
    const auto cutout_mesh = BinaryGreedyMesher::build(cutout_snapshot, pass_materials);
    check(cutout_mesh.pass(RenderPass::Opaque).vertices.empty() &&
          cutout_mesh.pass(RenderPass::Cutout).vertices.size() == 24U,
          "cutout material is emitted into its own render pass");

    TestWorld world{};
    world.cells[3U] = 9U;
    RaycastQuery query{
        .origin = {0.5, 0.5, 0.5}, .direction = {1.0, 0.0, 0.0}, .max_distance = 8.0,
        .context = &world, .get_block = get_block, .is_targetable = targetable,
    };
    BlockHit hit{};
    check(raycast_voxels(query, hit), "DDA hits a non-air voxel");
    check(hit.x == 3 && hit.state == 9U && hit.entered_face == HitFace::NegativeX,
          "DDA reports the correct cell, state and entry face");
    check(std::abs(hit.distance - 2.5) < 1.0e-9, "DDA returns metric block-space distance");

    TestWorld negative_world{};
    negative_world.cells[0U] = 5U;
    RaycastQuery negative_query{
        .origin = {1.0, 0.5, 0.5}, .direction = {-1.0, 0.0, 0.0}, .max_distance = 2.0,
        .context = &negative_world, .get_block = get_block, .is_targetable = targetable,
    };
    check(raycast_voxels(negative_query, hit) && hit.x == 0 && hit.distance == 0.0,
          "DDA handles negative rays starting exactly on a voxel boundary");
    query.max_distance = 2.49;
    check(!raycast_voxels(query, hit), "DDA does not report a hit beyond max distance");
    query.max_distance = 8.0;
    query.direction = {0.0, 0.0, 0.0};
    check(!raycast_voxels(query, hit), "DDA rejects a zero-length direction vector");

    // Exact edge/corner crossings advance every tied axis. A voxel touched only
    // at a zero-area edge is not considered entered by the ray.
    struct GridWorld3D { std::array<BlockStateId, 64> cells{}; } grid{};
    const auto grid_index = [](std::int64_t x, std::int64_t y, std::int64_t z) -> std::size_t {
        return static_cast<std::size_t>(x + 4 * (y + 4 * z));
    };
    const auto grid_get = [](const void* context, std::int64_t x, std::int64_t y, std::int64_t z) noexcept -> BlockStateId {
        const auto& data = *static_cast<const GridWorld3D*>(context);
        if (x < 0 || y < 0 || z < 0 || x >= 4 || y >= 4 || z >= 4) return 0U;
        return data.cells[static_cast<std::size_t>(x + 4 * (y + 4 * z))];
    };
    grid.cells[grid_index(1, 1, 1)] = 6U;
    RaycastQuery corner_query{
        .origin = {0.5, 0.5, 0.5}, .direction = {1.0, 1.0, 1.0}, .max_distance = 4.0,
        .context = &grid, .get_block = grid_get, .is_targetable = targetable,
    };
    const bool corner_hit = raycast_voxels(corner_query, hit);
    check(corner_hit && hit.x == 1 && hit.y == 1 && hit.z == 1 &&
          hit.entered_face == HitFace::NegativeX,
          "DDA advances all tied axes and chooses stable X-priority corner face");
    grid.cells.fill(0U);
    grid.cells[grid_index(1, 0, 0)] = 6U;
    check(!raycast_voxels(corner_query, hit),
          "DDA does not hit a voxel touched only at a zero-area corner");

    // Faces with different packed lighting must remain separate mesh keys.
    ChunkSnapshot18 lit_pair{};
    lit_pair.at(1U, 1U, 1U) = VoxelCell{1U, 0xF0U, 0U};
    lit_pair.at(2U, 1U, 1U) = VoxelCell{1U, 0xE0U, 0U};
    const auto lit_mesh = BinaryGreedyMesher::build(lit_pair, materials);
    check(lit_mesh.pass(RenderPass::Opaque).vertices.size() == 40U,
          "greedy mesher does not merge adjacent faces with different light values");

    FixedStepClock clock{};
    std::uint32_t steps = 0U;
    const auto result = clock.advance(0.1, [&steps](double step) {
        if (std::abs(step - 0.05) < 1.0e-12) ++steps;
    });
    check(result.steps == 2U && steps == 2U && clock.tick() == 2U,
          "fixed-step clock executes two 50ms ticks for a 100ms frame");
    const auto stall = clock.advance(5.0, [](double) {});
    check(stall.steps == 5U && stall.dropped_seconds > 4.0,
          "fixed-step clock bounds catch-up after a long stall");

    using namespace mineshaft::core;
    using namespace mineshaft::render;

    WorldOriginRebaser origin{};
    auto origin_result = origin.update({191.0, 0.0, 0.0});
    check(origin_result.valid && !origin_result.changed, "render origin remains stable inside the 192-block hysteresis threshold");
    origin_result = origin.update({193.0, 0.0, 0.0});
    check(origin_result.valid && origin_result.changed && origin.origin_blocks()[0] == 256 && origin_result.origin_delta.x == 256.0,
          "render origin snaps to a 256-block grid after the threshold");
    Vec3f relative{};
    check(origin.to_render_relative({10'001.0, 4.0, -2.0}, relative) && relative.x == 9'745.0F,
          "camera-relative transform subtracts the exact double-precision origin");
    WorldOriginRebaser far_origin{};
    const auto positive_update = far_origin.update({10'001.0, 0.0, 0.0});
    check(positive_update.changed && far_origin.origin_blocks()[0] == 9'984,
          "10,001-block camera position rebases to the nearest 256-block grid point");
    WorldOriginRebaser negative_origin{};
    check(negative_origin.update({-10'001.0, 0.0, 0.0}).changed && negative_origin.origin_blocks()[0] == -9'984,
          "negative world coordinates use symmetric nearest-grid origin rebasing");
    check(!negative_origin.update({std::numeric_limits<double>::infinity(), 0.0, 0.0}).valid
          && !negative_origin.to_render_relative({0.0, std::numeric_limits<double>::quiet_NaN(), 0.0}, relative),
          "render origin rejects non-finite coordinates without mutating state");

    alignas(256) std::array<std::byte, 1024> staging_memory{};
    StagingRing staging{staging_memory};
    const auto first = staging.reserve(700U, 256U);
    check(staging.valid() && static_cast<bool>(first) && first.slice.offset == 0U,
          "GPU staging ring reserves an aligned slice from mapped memory");
    if (first) {
        const auto bytes = staging.view(first.slice);
        check(bytes.size() == 700U, "staging slice exposes exactly its reserved mapped byte range");
        bytes[0] = std::byte{0x5AU};
        check(staging.commit(first.slice, 5U) == StagingError::None,
              "staging reservation commits against a timeline-semaphore value");
        check(staging.view(first.slice).empty(), "committed staging slices are no longer exposed for CPU mutation");
    }
    check(staging.reserve(400U, 16U).error == StagingError::OutOfSpace,
          "staging ring does not overwrite data still referenced by the GPU");
    check(staging.retire(4U) == 0U && staging.retire(5U) == 1U && staging.free_bytes() == 1024U,
          "staging ring reclaims only allocations whose timeline value has completed");

    alignas(256) std::array<std::byte, 1024> wrap_memory{};
    StagingRing wrap_ring{wrap_memory};
    const auto old_slice = wrap_ring.reserve(700U, 4U);
    const bool old_committed = old_slice && wrap_ring.commit(old_slice.slice, 10U) == StagingError::None;
    const auto old_retired = wrap_ring.retire(10U);
    const auto wrapped = wrap_ring.reserve(400U, 4U);
    const auto after_wrap = wrap_ring.reserve(300U, 4U);
    check(old_committed && old_retired == 1U && wrapped && wrapped.slice.offset == 0U
          && after_wrap && after_wrap.slice.offset == 400U,
          "staging ring wraps without returning a physically non-contiguous slice");
    check(wrap_ring.commit(wrapped.slice, 12U) == StagingError::None
          && wrap_ring.commit(after_wrap.slice, 11U) == StagingError::TimelineValueOutOfOrder
          && wrap_ring.commit(after_wrap.slice, 12U) == StagingError::None,
          "staging ring enforces monotonic GPU timeline commit order");
    check(wrap_ring.retire(11U) == 0U && wrap_ring.retire(12U) == 2U,
          "staging ring retires wrapped allocations in FIFO timeline order");

    alignas(256) std::array<std::byte, 4096> invalid_memory{};
    StagingRing validation_ring{invalid_memory};
    check(validation_ring.reserve(0U, 4U).error == StagingError::InvalidSize
          && validation_ring.reserve(8U, 3U).error == StagingError::InvalidAlignment,
          "staging ring rejects empty allocations and non-power-of-two alignment");
    const auto stale = validation_ring.reserve(4U, 4U);
    const bool stale_commit = stale && validation_ring.commit(stale.slice, 1U) == StagingError::None;
    const auto stale_retire = validation_ring.retire(1U);
    check(stale_commit && stale_retire == 1U
          && validation_ring.commit(stale.slice, 2U) == StagingError::InvalidOrStaleSlice,
          "staging ring rejects double commits and stale allocation tokens");
    bool queue_filled = true;
    for (std::size_t i = 0U; i < StagingRing::kMaxInFlightAllocations; ++i) {
        if (!validation_ring.reserve(1U, 1U)) { queue_filled = false; break; }
    }
    check(queue_filled && validation_ring.reserve(1U, 1U).error == StagingError::RecordQueueFull,
          "staging ring bounds metadata to 512 in-flight allocation records");

    alignas(256) std::array<std::byte, 1024> cycle_memory{};
    StagingRing cycle_ring{cycle_memory};
    const auto cycle_first = cycle_ring.reserve(700U, 4U);
    const bool cycle_commit = cycle_first && cycle_ring.commit(cycle_first.slice, 3U) == StagingError::None;
    const auto cycle_retired = cycle_ring.retire(3U);
    const auto full_cycle = cycle_ring.reserve(1024U, 256U);
    check(cycle_commit && cycle_retired == 1U && full_cycle && full_cycle.slice.offset == 0U,
          "empty staging ring resets absolute cursors and recovers alignment padding");

    alignas(256) std::array<std::byte, 1024> cancel_memory{};
    StagingRing cancel_ring{cancel_memory};
    const auto cancel_a = cancel_ring.reserve(128U, 16U);
    const auto cancel_b = cancel_ring.reserve(256U, 16U);
    check(cancel_a && cancel_b
          && cancel_ring.cancel(cancel_a.slice) == StagingError::NotMostRecentReservation
          && cancel_ring.cancel(cancel_b.slice) == StagingError::None
          && cancel_ring.cancel(cancel_b.slice) == StagingError::InvalidOrStaleSlice,
          "staging ring permits safe LIFO cancellation of unsubmitted reservations only");
    check(cancel_ring.commit(cancel_a.slice, 1U) == StagingError::None
          && cancel_ring.view(cancel_a.slice).empty() && cancel_ring.retire(1U) == 1U,
          "committing a staging slice removes its writable CPU view until GPU retirement");

    using namespace mineshaft::world;
    using namespace mineshaft::generation;

    BlockAddress negative_address{};
    const bool located_negative = locate_block({-17, -1, -16}, negative_address);
    check(located_negative
          && negative_address.chunk.x == -2
          && negative_address.section_y == 3U
          && negative_address.chunk.z == -1
          && negative_address.local_x == 15U
          && negative_address.local_y == 15U
          && negative_address.local_z == 0U,
          "world block addressing uses floor division and zero-based vertical sections");

    BlockAddress bottom_address{};
    BlockAddress top_address{};
    const bool bottom_valid = locate_block({0, kWorldMinY, 0}, bottom_address);
    const bool top_valid = locate_block({0, kWorldMaxY, 0}, top_address);
    BlockAddress unchanged{.chunk = {77, 88}, .section_y = 9U, .local_x = 1U, .local_y = 2U, .local_z = 3U};
    const BlockAddress before_invalid = unchanged;
    const bool below_invalid = locate_block({0, static_cast<std::int64_t>(kWorldMinY) - 1, 0}, unchanged);
    const bool above_invalid = locate_block({0, static_cast<std::int64_t>(kWorldMaxY) + 1, 0}, unchanged);
    check(bottom_valid && top_valid
          && bottom_address.section_y == 0U && bottom_address.local_y == 0U
          && top_address.section_y == 23U && top_address.local_y == 15U
          && !below_invalid && !above_invalid && unchanged == before_invalid,
          "world addressing enforces Y=-64..319 across 24 sections without modifying failed output");

    bool all_indices_round_trip = true;
    for (std::uint32_t index = 0U; index < kBlocksPerSubChunkCount; ++index) {
        const auto local = local_from_index(static_cast<std::uint16_t>(index));
        const auto round_trip = local_index(local);
        if (!round_trip || *round_trip != index) { all_indices_round_trip = false; break; }
    }
    check(all_indices_round_trip && !local_index({16U, 0U, 0U}),
          "all 4096 local voxel indices round-trip through canonical XYZ coordinates");

    const BlockPos extreme_positions[] = {
        {std::numeric_limits<std::int64_t>::min(), 0, std::numeric_limits<std::int64_t>::min()},
        {std::numeric_limits<std::int64_t>::max(), 0, std::numeric_limits<std::int64_t>::max()},
    };
    bool extremes_round_trip = true;
    for (const BlockPos position : extreme_positions) {
        BlockAddress address{};
        BlockPos restored{};
        if (!locate_block(position, address) || !compose_block_position(address, restored) || restored != position) {
            extremes_round_trip = false;
            break;
        }
    }
    check(extremes_round_trip,
          "block addressing composes losslessly at signed 64-bit horizontal extremes");

    const auto task_seed = derive_task_seed(42U, 0U, -12, 35, 2U, 0xABCDEFU);
    check(derive_task_seed(42U, 0U, -12, 35, 2U, 0xABCDEFU) == task_seed
          && derive_task_seed(43U, 0U, -12, 35, 2U, 0xABCDEFU) != task_seed
          && derive_task_seed(42U, 1U, -12, 35, 2U, 0xABCDEFU) != task_seed
          && derive_task_seed(42U, 0U, -11, 35, 2U, 0xABCDEFU) != task_seed
          && derive_task_seed(42U, 0U, -12, 36, 2U, 0xABCDEFU) != task_seed
          && derive_task_seed(42U, 0U, -12, 35, 3U, 0xABCDEFU) != task_seed
          && derive_task_seed(42U, 0U, -12, 35, 2U, 0xABCDEEU) != task_seed
          && derive_task_seed(42U, 0U, std::numeric_limits<std::int64_t>::min(), 35, 2U, 0xABCDEFU) != task_seed,
          "generation task seed is reproducible and domain-separates all task identity fields");
    SplitMix64Rng splitmix_rng{0U};
    const bool rng_stable = splitmix_rng.next_u64() == 0xE220A8397B1DCDAFULL;
    const auto bounded_value = splitmix_rng.next_bounded(7U);
    const double unit_value = splitmix_rng.next_unit_double();
    check(rng_stable && !splitmix_rng.next_bounded(0U) && bounded_value && *bounded_value < 7U
          && unit_value >= 0.0 && unit_value < 1.0,
          "SplitMix64 stream has fixed reference output, unbiased bounds and [0,1) double samples");

    {
        SubChunkPool column_pool;
        ChunkColumn column{{-7, 12}, column_pool};
        bool sections_valid = column.position() == ChunkPos{-7, 12}
            && column.section_count() == 24U
            && column.section(0U) != nullptr
            && column.section(23U) != nullptr
            && column.section(24U) == nullptr
            && column.section(0U)->bits_per_entry() == 0U
            && column.section(23U)->get(0U) == 0U;
        for (std::uint8_t section_y = 0U; section_y < 24U; ++section_y) {
            const auto* current = column.section(section_y);
            if (current == nullptr || current->bits_per_entry() != 0U || current->get(0U) != 0U) {
                sections_valid = false;
                break;
            }
        }
        const bool last_section_write = column.section(23U)->set(4095U, BlockStateId{9U})
            && column.section(23U)->get(4095U) == 9U;
        check(sections_valid && last_section_write,
              "chunk column owns 24 addressable palette sub-chunks across the full vertical range");

        const GenerationTicket first_ticket = column.generation_ticket();
        std::atomic<std::uint32_t> wins{};
        std::thread first_worker([&] {
            if (column.try_advance(first_ticket, GenerationStage::StructureStarts)) {
                wins.fetch_add(1U, std::memory_order_relaxed);
            }
        });
        std::thread second_worker([&] {
            if (column.try_advance(first_ticket, GenerationStage::StructureStarts)) {
                wins.fetch_add(1U, std::memory_order_relaxed);
            }
        });
        first_worker.join();
        second_worker.join();
        check(wins.load(std::memory_order_relaxed) == 1U
              && column.generation_ticket().completed_stage == GenerationStage::StructureStarts
              && !column.try_advance(first_ticket, GenerationStage::StructureRefs)
              && !column.try_advance(column.generation_ticket(), GenerationStage::Features),
              "generation stage CAS allows one winner and rejects stale or skipped transitions");

        const GenerationTicket stale_ticket = column.generation_ticket();
        const bool invalidated = column.invalidate_generation();
        const GenerationTicket new_ticket = column.generation_ticket();
        check(invalidated && new_ticket.revision == stale_ticket.revision + 1U
              && new_ticket.completed_stage == GenerationStage::Empty
              && !column.try_advance(stale_ticket, GenerationStage::StructureRefs)
              && column.try_advance(new_ticket, GenerationStage::StructureStarts),
              "generation invalidation advances revision and rejects outstanding worker tickets");

        bool completed_all_stages = true;
        while (completed_all_stages) {
            const GenerationTicket ticket = column.generation_ticket();
            const auto current = static_cast<std::uint8_t>(ticket.completed_stage);
            if (ticket.completed_stage == GenerationStage::Full) break;
            const auto next = static_cast<GenerationStage>(static_cast<std::uint8_t>(current + 1U));
            if (!column.try_advance(ticket, next)) completed_all_stages = false;
        }
        check(completed_all_stages
              && column.generation_ticket().completed_stage == GenerationStage::Full
              && !column.try_advance(column.generation_ticket(), GenerationStage::Full),
              "generation pipeline advances through every ordered stage exactly once");
    }

    {
        SubChunkPool hash_pool;
        ChunkColumn empty_column{{-2, 5}, hash_pool};
        const std::uint64_t empty_hash = hash_column_state(empty_column, DimensionId{0U});
        check(empty_hash == 0x15E2AC2BDCC70D16ULL,
              "column state hash matches the version-1 canonical empty-column reference value");
        check(hash_column_state(empty_column, DimensionId{0U}) == empty_hash
              && hash_column_state(empty_column, DimensionId{1U}) != empty_hash,
              "column state hash is stable and includes the dimension identifier");

        ChunkColumn other_position{{-1, 5}, hash_pool};
        check(hash_column_state(other_position, DimensionId{0U}) != empty_hash,
              "column state hash includes full signed horizontal chunk coordinates");

        ChunkColumn compactable{{-2, 5}, hash_pool, BlockStateId{1U}};
        ChunkColumn canonical{{-2, 5}, hash_pool, BlockStateId{1U}};
        auto* compact_section = compactable.section(0U);
        auto* canonical_section = canonical.section(0U);
        bool initialized = compact_section != nullptr && canonical_section != nullptr;
        if (initialized) {
            for (std::uint32_t index = 0U; index < 15U; ++index) {
                initialized = initialized
                    && compact_section->set(index, static_cast<BlockStateId>(index + 2U))
                    && canonical_section->set(index, static_cast<BlockStateId>(index + 2U));
            }
            initialized = initialized && compact_section->set(15U, BlockStateId{17U})
                && compact_section->set(15U, BlockStateId{1U});
        }
        const std::uint64_t before_compaction = hash_column_state(compactable, DimensionId{0U});
        const std::uint64_t canonical_hash = hash_column_state(canonical, DimensionId{0U});
        const bool compacted = initialized && compact_section->bits_per_entry() == 8U
            && compact_section->compact();
        check(initialized && compacted && compact_section->bits_per_entry() == 4U
              && before_compaction == canonical_hash
              && hash_column_state(compactable, DimensionId{0U}) == canonical_hash,
              "canonical column hash ignores palette representation and survives compaction");

        const std::uint64_t before_edit = hash_column_state(canonical, DimensionId{0U});
        const bool edited = canonical_section != nullptr
            && canonical_section->set(4095U, BlockStateId{99U});
        check(edited && hash_column_state(canonical, DimensionId{0U}) != before_edit,
              "column state hash changes when a canonical voxel state changes");
    }

    {
        TerrainGenerator terrain_a{0x4D494E4553484146ULL, DimensionId{0U}};
        TerrainGenerator terrain_b{0x4D494E4553484146ULL, DimensionId{0U}};
        TerrainGenerator terrain_other_dimension{0x4D494E4553484146ULL, DimensionId{1U}};
        const auto first_sample = terrain_a.sample(-12'345, 9'876);
        const auto second_sample = terrain_b.sample(-12'345, 9'876);
        const auto dimension_sample = terrain_other_dimension.sample(-12'345, 9'876);
        check(terrain_a.noise_version() == 1U
              && first_sample.surface_y == 43
              && first_sample.biome == BiomeId::Ocean
              && first_sample.fields.continentalness == -15'906
              && first_sample.fields.erosion == -12'608
              && first_sample.fields.peaks_valleys == -3'382
              && first_sample.fields.temperature == -11'022
              && first_sample.fields.humidity == -5'930
              && first_sample.fields.weirdness == 9'545,
              "terrain generator version 1 matches its fixed-point golden sample");
        check(first_sample.surface_y == second_sample.surface_y
              && first_sample.biome == second_sample.biome
              && first_sample.fields.continentalness == second_sample.fields.continentalness
              && first_sample.fields.erosion == second_sample.fields.erosion
              && first_sample.fields.peaks_valleys == second_sample.fields.peaks_valleys
              && first_sample.fields.temperature == second_sample.fields.temperature
              && first_sample.fields.humidity == second_sample.fields.humidity
              && first_sample.fields.weirdness == second_sample.fields.weirdness,
              "fixed-point multi-field terrain sampler is deterministic for identical world identity");
        check(first_sample.fields.continentalness != dimension_sample.fields.continentalness
              || first_sample.fields.weirdness != dimension_sample.fields.weirdness
              || first_sample.surface_y != dimension_sample.surface_y,
              "terrain noise domains include the dimension identifier");
        const auto min_sample = terrain_a.sample(std::numeric_limits<std::int64_t>::min(),
                                                 std::numeric_limits<std::int64_t>::min());
        const auto max_sample = terrain_a.sample(std::numeric_limits<std::int64_t>::max(),
                                                 std::numeric_limits<std::int64_t>::max());
        check(min_sample.surface_y >= world::kWorldMinY && min_sample.surface_y <= world::kWorldMaxY
              && max_sample.surface_y >= world::kWorldMinY && max_sample.surface_y <= world::kWorldMaxY,
              "terrain sampling handles signed 64-bit horizontal coordinate extremes without overflow");

        SubChunkPool terrain_pool;
        ChunkColumn terrain_column{{-7, 12}, terrain_pool};
        TerrainGenerator test_sea_terrain{0x123456789ABCDEF0ULL, DimensionId{0U},
                                          TerrainGeneratorConfig{319}};
        const auto wrong_stage = test_sea_terrain.generate_noise(terrain_column);
        const auto first_stage = terrain_column.generation_ticket();
        const bool to_structures = terrain_column.try_advance(first_stage, GenerationStage::StructureStarts);
        const auto second_stage = terrain_column.generation_ticket();
        const bool to_refs = terrain_column.try_advance(second_stage, GenerationStage::StructureRefs);
        const auto third_stage = terrain_column.generation_ticket();
        const bool to_biomes = terrain_column.try_advance(third_stage, GenerationStage::Biomes);
        const auto known_sample = test_sea_terrain.sample((-7 * 16) + 3, (12 * 16) + 5);
        const auto noise_result = test_sea_terrain.generate_noise(terrain_column);
        const bool base_is_stone = read_local_block(terrain_column, 3U, 5U, known_sample.surface_y)
            == static_cast<BlockStateId>(TerrainBlockId::Stone);
        const bool base_above_is_air = read_local_block(terrain_column, 3U, 5U,
            static_cast<std::int32_t>(known_sample.surface_y) + 1)
            == static_cast<BlockStateId>(TerrainBlockId::Air);
        check(wrong_stage.error == TerrainGenerationError::WrongGenerationStage
              && to_structures && to_refs && to_biomes && static_cast<bool>(noise_result)
              && terrain_column.generation_ticket().completed_stage == GenerationStage::Noise
              && noise_result.stats.solid_blocks_written > 0U
              && base_is_stone && base_above_is_air,
              "base terrain stage fills solid stone columns and advances Biomes to Noise");
        const auto surface_result = test_sea_terrain.apply_surface_rules(terrain_column);
        check(static_cast<bool>(surface_result)
              && terrain_column.generation_ticket().completed_stage == GenerationStage::Surface
              && surface_result.stats.surface_blocks_written >= 256U
              && surface_result.stats.water_blocks_written > 0U
              && read_local_block(terrain_column, 3U, 5U, known_sample.surface_y + 1)
                  == static_cast<BlockStateId>(TerrainBlockId::Water)
              && read_local_block(terrain_column, 3U, 5U, 319)
                  == static_cast<BlockStateId>(TerrainBlockId::Water)
              && test_sea_terrain.apply_surface_rules(terrain_column).error
                  == TerrainGenerationError::WrongGenerationStage,
              "surface rules apply biome top layers, ocean fill and the Noise-to-Surface transition");

        check(hash_column_state(terrain_column, DimensionId{0U}) == 0x4E8831B6C8D8D522ULL,
              "version-1 terrain generation matches its golden whole-column content hash");

        SubChunkPool overflow_pool;
        ChunkColumn overflow_column{{std::numeric_limits<std::int64_t>::max(), 0}, overflow_pool};
        const auto overflow_ticket = overflow_column.generation_ticket();
        const bool overflow_1 = overflow_column.try_advance(overflow_ticket, GenerationStage::StructureStarts);
        const auto overflow_ticket_2 = overflow_column.generation_ticket();
        const bool overflow_2 = overflow_column.try_advance(overflow_ticket_2, GenerationStage::StructureRefs);
        const auto overflow_ticket_3 = overflow_column.generation_ticket();
        const bool overflow_3 = overflow_column.try_advance(overflow_ticket_3, GenerationStage::Biomes);
        check(overflow_1 && overflow_2 && overflow_3
              && test_sea_terrain.generate_noise(overflow_column).error
                  == TerrainGenerationError::UnrepresentableChunkCoordinate
              && overflow_column.generation_ticket().completed_stage == GenerationStage::Biomes,
              "terrain generation rejects chunk origins whose 16-block extent overflows int64");
    }

    {
        using namespace mineshaft::lighting;
        LightInput sky_input{};
        sky_input.incoming_sky.fill(15U);
        LightVolume sky_volume{};
        const bool sky_solved = solve_reference_light(sky_input, sky_volume);
        check(sky_solved && sky_volume.at(7U, 0U, 9U).sky() == 15U
              && sky_volume.at(7U, 15U, 9U).sky() == 15U
              && sky_volume.at(7U, 8U, 9U).block() == 0U,
              "reference lighting preserves full direct skylight through transparent columns");

        LightInput blocked_sky_input{};
        blocked_sky_input.incoming_sky.fill(15U);
        for (std::uint32_t z = 0U; z < 16U; ++z) {
            for (std::uint32_t x = 0U; x < 16U; ++x) {
                blocked_sky_input.materials[LightVolume::index(x, 8U, z)].opacity = 15U;
            }
        }
        LightVolume blocked_sky{};
        const bool blocked_solved = solve_reference_light(blocked_sky_input, blocked_sky);
        check(blocked_solved && blocked_sky.at(7U, 9U, 9U).sky() == 15U
              && blocked_sky.at(7U, 8U, 9U).sky() == 0U
              && blocked_sky.at(7U, 7U, 9U).sky() == 0U,
              "opaque full-section ceiling stops direct and propagated skylight");

        LightInput emitter_input{};
        const std::uint32_t emitter = LightVolume::index(7U, 8U, 8U);
        emitter_input.materials[emitter].block_emission = 15U;
        LightVolume emitter_light{};
        const bool emitter_solved = solve_reference_light(emitter_input, emitter_light);
        check(emitter_solved && emitter_light.at(7U, 8U, 8U).block() == 15U
              && emitter_light.at(8U, 8U, 8U).block() == 14U
              && emitter_light.at(9U, 8U, 8U).block() == 13U,
              "block emission propagates six-directionally with one-level air attenuation");

        LightInput wall_input{};
        wall_input.materials[emitter].block_emission = 15U;
        for (std::uint32_t z = 0U; z < 16U; ++z) {
            for (std::uint32_t y = 0U; y < 16U; ++y) {
                wall_input.materials[LightVolume::index(8U, y, z)].opacity = 15U;
            }
        }
        wall_input.materials[LightVolume::index(6U, 8U, 8U)].opacity = 3U;
        LightVolume wall_light{};
        const bool wall_solved = solve_reference_light(wall_input, wall_light);
        check(wall_solved && wall_light.at(6U, 8U, 8U).block() == 12U
              && wall_light.at(9U, 8U, 8U).block() == 0U,
              "material opacity attenuates entry and a full opaque wall blocks light leakage");

        ChunkSnapshot18 light_snapshot{};
        light_snapshot.at(1U, 1U, 1U).state_id = 42U;
        light_snapshot.at(1U, 1U, 1U).packed_ao_flags = 3U;
        light_snapshot.at(0U, 0U, 0U).packed_light = 0xA5U;
        apply_to_snapshot(emitter_light, light_snapshot);
        check(light_snapshot.at(8U, 9U, 9U).packed_light
                  == LightChannels::encode(0U, 15U).packed
              && light_snapshot.at(1U, 1U, 1U).state_id == 42U
              && light_snapshot.at(1U, 1U, 1U).packed_ao_flags == 3U
              && light_snapshot.at(0U, 0U, 0U).packed_light == 0xA5U,
              "lighting result copies only into padded snapshot interior and preserves state, AO and halo");

        LightInput random_input{};
        std::mt19937_64 light_rng{0x4C49474854494E47ULL};
        for (std::uint32_t index = 0U; index < kLightVoxelCount; ++index) {
            random_input.materials[index].opacity = static_cast<std::uint8_t>(light_rng() % 16U);
        }
        for (std::uint32_t source = 0U; source < 48U; ++source) {
            const auto index = static_cast<std::uint32_t>(light_rng() % kLightVoxelCount);
            const auto emission = static_cast<std::uint8_t>(1U + (light_rng() % 15U));
            random_input.materials[index].block_emission =
                std::max(random_input.materials[index].block_emission, emission);
        }
        LightVolume random_light{};
        bool random_solved = solve_reference_light(random_input, random_light);
        std::array<std::uint8_t, kLightVoxelCount> expected_block{};
        std::priority_queue<std::pair<std::uint8_t, std::uint16_t>> oracle_queue;
        for (std::uint32_t index = 0U; index < kLightVoxelCount; ++index) {
            const auto emission = random_input.materials[index].block_emission;
            if (emission != 0U) {
                expected_block[index] = emission;
                oracle_queue.emplace(emission, static_cast<std::uint16_t>(index));
            }
        }
        while (!oracle_queue.empty()) {
            const auto [level, raw_index] = oracle_queue.top();
            oracle_queue.pop();
            const std::uint32_t index = raw_index;
            if (expected_block[index] != level || level <= 1U) continue;
            const std::uint32_t x = index % 16U;
            const std::uint32_t z = (index / 16U) % 16U;
            const std::uint32_t y = index / 256U;
            const auto oracle_relax = [&](std::uint32_t nx, std::uint32_t ny, std::uint32_t nz) {
                const std::uint32_t next = LightVolume::index(nx, ny, nz);
                const std::uint8_t cost = std::max<std::uint8_t>(1U, random_input.materials[next].opacity);
                if (level <= cost) return;
                const std::uint8_t candidate = static_cast<std::uint8_t>(level - cost);
                if (candidate > expected_block[next]) {
                    expected_block[next] = candidate;
                    oracle_queue.emplace(candidate, static_cast<std::uint16_t>(next));
                }
            };
            if (x < 15U) oracle_relax(x + 1U, y, z);
            if (x > 0U) oracle_relax(x - 1U, y, z);
            if (y < 15U) oracle_relax(x, y + 1U, z);
            if (y > 0U) oracle_relax(x, y - 1U, z);
            if (z < 15U) oracle_relax(x, y, z + 1U);
            if (z > 0U) oracle_relax(x, y, z - 1U);
        }
        bool matches_oracle = random_solved;
        for (std::uint32_t index = 0U; index < kLightVoxelCount && matches_oracle; ++index) {
            const std::uint32_t x = index % 16U;
            const std::uint32_t z = (index / 16U) % 16U;
            const std::uint32_t y = index / 256U;
            matches_oracle = random_light.at(x, y, z).block() == expected_block[index];
        }
        check(matches_oracle,
              "bounded light queue matches an independent priority-queue oracle on randomized opacity and emitters");

        LightVolume unchanged_output{};
        unchanged_output.packed.fill(0xA5U);
        LightInput invalid_input{};
        invalid_input.materials[0U].opacity = 16U;
        const bool invalid_accepted = solve_reference_light(invalid_input, unchanged_output);
        check(!invalid_accepted && unchanged_output.packed[0U] == 0xA5U
              && unchanged_output.packed.back() == 0xA5U,
              "lighting solver rejects non-4-bit material inputs without mutating output");
    }


    {
        using namespace mineshaft::world;
        ChunkColumn nw{{-11, 19}, pool};
        ChunkColumn north{{-10, 19}, pool};
        ChunkColumn ne{{-9, 19}, pool};
        ChunkColumn west{{-11, 20}, pool};
        ChunkColumn center{{-10, 20}, pool};
        ChunkColumn east{{-9, 20}, pool};
        ChunkColumn sw{{-11, 21}, pool};
        ChunkColumn south{{-10, 21}, pool};
        ChunkColumn se{{-9, 21}, pool};
        const std::array<const ChunkColumn*, 9> columns{
            &nw, &north, &ne, &west, &center, &east, &sw, &south, &se};
        const ChunkNeighborhoodView view{columns};
        constexpr std::uint8_t target_section = 12U;
        constexpr std::uint32_t base_y = static_cast<std::uint32_t>(target_section) * 16U;
        (void)center.section(target_section)->set(SubChunk::index_of(0U, 0U, 0U), 101U);
        (void)west.section(target_section)->set(SubChunk::index_of(15U, 0U, 0U), 102U);
        (void)east.section(target_section)->set(SubChunk::index_of(0U, 0U, 0U), 103U);
        (void)center.section(static_cast<std::uint8_t>(target_section - 1U))->set(SubChunk::index_of(0U, 15U, 0U), 104U);
        (void)center.section(static_cast<std::uint8_t>(target_section + 1U))->set(SubChunk::index_of(0U, 0U, 0U), 105U);
        (void)nw.section(target_section)->set(SubChunk::index_of(15U, 0U, 15U), 106U);

        ChunkSnapshot18 snapshot{};
        ChunkSnapshotStamp snapshot_stamp{};
        const auto built = build_chunk_snapshot(view, target_section, snapshot, snapshot_stamp);
        check(built && snapshot.at(1U, 1U, 1U).state_id == 101U
              && snapshot.at(0U, 1U, 1U).state_id == 102U
              && snapshot.at(17U, 1U, 1U).state_id == 103U,
              "neighbour snapshot copies center and both horizontal face halos");
        check(snapshot.at(1U, 0U, 1U).state_id == 104U
              && snapshot.at(1U, 17U, 1U).state_id == 105U,
              "neighbour snapshot crosses the vertical sub-chunk boundary in both directions");
        check(snapshot.at(0U, 1U, 0U).state_id == 106U
              && snapshot_stamp.center == ChunkPos{-10, 20}
              && snapshot_stamp.section_y == target_section,
              "neighbour snapshot includes diagonal corner halos and deterministic stamp identity");
        check(is_chunk_snapshot_current(view, snapshot_stamp),
              "neighbour snapshot remains current while all captured columns are unchanged");

        (void)center.section(target_section)->set(SubChunk::index_of(1U, 0U, 0U), 107U);
        check(!is_chunk_snapshot_current(view, snapshot_stamp),
              "a voxel edit invalidates the captured neighbour snapshot revision stamp");

        ChunkSnapshot18 bottom_snapshot{};
        ChunkSnapshotStamp bottom_stamp{};
        const auto bottom_build = build_chunk_snapshot(view, 0U, bottom_snapshot, bottom_stamp);
        ChunkSnapshot18 top_snapshot{};
        ChunkSnapshotStamp top_stamp{};
        const auto top_build = build_chunk_snapshot(view, 23U, top_snapshot, top_stamp);
        check(bottom_build && bottom_snapshot.at(1U, 0U, 1U).state_id == 0U
              && top_build && top_snapshot.at(1U, 17U, 1U).state_id == 0U,
              "neighbour snapshot treats world Y=-65 and Y=320 as air boundaries");

        std::array<const ChunkColumn*, 9> sparse_columns{};
        sparse_columns[4U] = &center;
        ChunkNeighborhoodView sparse_view{sparse_columns};
        ChunkSnapshot18 sparse_snapshot{};
        ChunkSnapshotStamp sparse_stamp{};
        const auto sparse_build = build_chunk_snapshot(sparse_view, target_section, sparse_snapshot, sparse_stamp);
        check(sparse_build && sparse_snapshot.at(0U, 1U, 1U).state_id == 0U
              && is_chunk_snapshot_current(sparse_view, sparse_stamp),
              "missing neighbour columns are explicit air in a valid streaming snapshot");
        sparse_columns[3U] = &west;
        const ChunkNeighborhoodView loaded_view{sparse_columns};
        check(!is_chunk_snapshot_current(loaded_view, sparse_stamp),
              "a newly loaded neighbour invalidates the earlier air-halo snapshot");

        ChunkSnapshot18 unchanged_snapshot{};
        unchanged_snapshot.at(1U, 1U, 1U).state_id = 777U;
        ChunkSnapshotStamp unchanged_stamp{};
        unchanged_stamp.center = {77, 88};
        const auto bad_section = build_chunk_snapshot(view, 24U, unchanged_snapshot, unchanged_stamp);
        check(bad_section.error == SnapshotBuildError::InvalidSection
              && unchanged_snapshot.at(1U, 1U, 1U).state_id == 777U
              && unchanged_stamp.center == ChunkPos{77, 88},
              "snapshot builder rejects invalid section indexes without mutating outputs");

        ChunkColumn wrong_east{{500, 500}, pool};
        auto wrong_columns = columns;
        wrong_columns[5U] = &wrong_east;
        ChunkSnapshotStamp mismatch_stamp{};
        const auto mismatch = build_chunk_snapshot(ChunkNeighborhoodView{wrong_columns},
            target_section, unchanged_snapshot, mismatch_stamp);
        check(mismatch.error == SnapshotBuildError::NeighborCoordinateMismatch
              && unchanged_snapshot.at(1U, 1U, 1U).state_id == 777U,
              "snapshot builder rejects a neighbour installed at the wrong chunk coordinate");

        std::array<const ChunkColumn*, 9> absent_center_columns{};
        ChunkSnapshotStamp absent_center_stamp{};
        const auto absent_center = build_chunk_snapshot(ChunkNeighborhoodView{absent_center_columns},
            target_section, unchanged_snapshot, absent_center_stamp);
        check(absent_center.error == SnapshotBuildError::MissingCenter,
              "snapshot builder requires the center column to exist");
        (void)base_y;
    }

    using namespace mineshaft::persistence;
    constexpr std::array<std::byte, 9> codec_crc_reference{
        std::byte{'1'}, std::byte{'2'}, std::byte{'3'}, std::byte{'4'}, std::byte{'5'},
        std::byte{'6'}, std::byte{'7'}, std::byte{'8'}, std::byte{'9'}};
    check(crc32c(codec_crc_reference) == 0xE3069283U,
          "CRC32C matches the standard 123456789 reference vector");
    const auto first_region_slot = region_local_index(0U, 0U);
    const auto last_region_slot = region_local_index(31U, 31U);
    check(first_region_slot == 0U && last_region_slot == 1023U
          && !region_local_index(32U, 0U).has_value(),
          "32x32 region slot mapping is bounded and row-major");

    constexpr std::array<std::byte, 7> saved_payload{
        std::byte{0x10}, std::byte{0x20}, std::byte{0x30}, std::byte{0x40},
        std::byte{0x50}, std::byte{0x60}, std::byte{0x70}};
    std::array<std::byte, kChunkRecordHeaderBytes + saved_payload.size()> encoded_record{};
    std::uint32_t encoded_record_bytes = 999U;
    const bool codec_record_encoded = encode_chunk_record(0x12345678U, saved_payload,
        encoded_record, encoded_record_bytes) == RegionCodecError::None;
    RegionMetadata codec_region_metadata{};
    codec_region_metadata.identity = RegionIdentity{std::numeric_limits<std::int64_t>::min(),
        std::numeric_limits<std::int64_t>::max(), 7U, 0x1122334455667788ULL};
    const auto saved_slot = region_local_index(1U, 2U);
    if (saved_slot.has_value()) {
        codec_region_metadata.entries[*saved_slot] = RegionDirectoryEntry{
            kRegionMetadataBytes, static_cast<std::uint32_t>(saved_payload.size()),
            static_cast<std::uint32_t>(saved_payload.size()), crc32c(saved_payload),
            kRegionSchemaFlagsV1};
    }
    std::array<std::byte, kRegionMetadataBytes> codec_metadata_bytes{};
    const auto encoded_metadata_error = encode_region_metadata(codec_region_metadata, codec_metadata_bytes);
    check(codec_record_encoded && encoded_record_bytes == encoded_record.size()
          && encoded_metadata_error == RegionCodecError::None
          && std::to_integer<std::uint8_t>(codec_metadata_bytes[4U]) == kRegionFormatVersion,
          "region metadata v2 and a version-1 raw chunk record encode into fixed-size buffers");

    RegionMetadata codec_decoded_metadata{};
    const std::uint64_t codec_complete_region_bytes = kRegionMetadataBytes + encoded_record.size();
    const auto decoded_metadata_error = decode_region_metadata(codec_metadata_bytes,
        codec_complete_region_bytes, codec_decoded_metadata);
    check(decoded_metadata_error == RegionCodecError::None
          && codec_decoded_metadata.identity.region_x == std::numeric_limits<std::int64_t>::min()
          && codec_decoded_metadata.identity.region_z == std::numeric_limits<std::int64_t>::max()
          && codec_decoded_metadata.identity.dimension == 7U
          && codec_decoded_metadata.identity.saved_revision == 0x1122334455667788ULL
          && codec_decoded_metadata.entries[*saved_slot].offset == kRegionMetadataBytes,
          "region header round-trips signed 64-bit region coordinates and directory metadata");

    std::array<std::byte, saved_payload.size()> codec_decoded_payload{};
    codec_decoded_payload.fill(std::byte{0xA5});
    std::uint32_t codec_decoded_generation = 0U;
    const auto codec_record_decode_error = decode_chunk_record(encoded_record,
        codec_decoded_metadata.entries[*saved_slot], codec_decoded_payload, codec_decoded_generation);
    check(codec_record_decode_error == RegionCodecError::None && codec_decoded_generation == 0x12345678U
          && codec_decoded_payload == saved_payload,
          "chunk record validates header and payload CRC32C before restoring bytes");

    auto codec_overlapping_record = encoded_record;
    const auto codec_overlap_error = decode_chunk_record(
        codec_overlapping_record, codec_decoded_metadata.entries[*saved_slot],
        std::span<std::byte>{codec_overlapping_record}.subspan(kChunkRecordHeaderBytes - 2U,
            saved_payload.size()), codec_decoded_generation);
    check(codec_overlap_error == RegionCodecError::None
          && std::equal(saved_payload.begin(), saved_payload.end(),
              codec_overlapping_record.begin() + static_cast<std::ptrdiff_t>(kChunkRecordHeaderBytes - 2U)),
          "chunk record decode safely supports overlapping source and destination spans");

    auto codec_bad_record = encoded_record;
    codec_bad_record.back() ^= std::byte{0x01};
    codec_decoded_payload.fill(std::byte{0xA5});
    codec_decoded_generation = 55U;
    const auto codec_bad_payload_error = decode_chunk_record(codec_bad_record,