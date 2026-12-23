#pragma once

#include "mineshaft/game/block_registry.hpp"
#include "mineshaft/game/game_runtime.hpp"
#include "mineshaft/generation/terrain_generator.hpp"
#include "mineshaft/world/chunk_column.hpp"
#include "mineshaft/world/greedy_mesher.hpp"
#include "mineshaft/world/voxel_raycast.hpp"

#include <array>
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

namespace mineshaft::game {

class CraftingGrid;

struct VoxelSweepResult final {
    double dx{};
    double dy{};
    double dz{};
    bool collided_x{};
    bool collided_y{};
    bool collided_z{};
    bool started_overlapping{};
};

struct WorldBlockEdit final {
    std::int64_t x{};
    std::int32_t y{};
    std::int64_t z{};
    BlockStateId state{};
    friend constexpr bool operator==(const WorldBlockEdit&, const WorldBlockEdit&) noexcept = default;
};

// A bounded, deterministic native voxel-world window. Five-by-five columns
// are generated so the inner three-by-three render window always has a full
// neighbour halo. The class is single-writer; callers must not mutate columns
// while a mesh is being built.
class VoxelWorld final {
public:
    static constexpr std::int32_t kGeneratedRadius = 2;
    static constexpr std::int32_t kRenderedRadius = 1;
    static constexpr std::size_t kColumnCount = 25U;
    static constexpr std::size_t kMaterialCount = kBlockDefinitionCount;
    static constexpr std::size_t kMaximumPersistedEdits = 8192U;

    explicit VoxelWorld(std::uint64_t seed, world::ChunkPos center = {}) noexcept;
    VoxelWorld(const VoxelWorld&) = delete;
    VoxelWorld& operator=(const VoxelWorld&) = delete;

    [[nodiscard]] bool generate();
    [[nodiscard]] bool generated() const noexcept { return generated_; }
    [[nodiscard]] std::uint64_t world_seed() const noexcept { return seed_; }
    [[nodiscard]] world::ChunkPos center_chunk() const noexcept { return center_; }

    [[nodiscard]] BlockStateId get_block(std::int64_t x, std::int64_t y,
                                         std::int64_t z) const noexcept;
    [[nodiscard]] bool set_block(std::int64_t x, std::int64_t y, std::int64_t z,
                                 BlockStateId state);
    [[nodiscard]] bool restore_edits(std::span<const WorldBlockEdit> edits);
    [[nodiscard]] bool is_crafting_table_at(std::int64_t x, std::int64_t y,
                                           std::int64_t z) const noexcept;
    // Range-only station check; callers must use the current raycast hit to
    // enforce line of sight before opening the 3x3 interface.
    [[nodiscard]] bool has_crafting_table_within_reach(Vec3d player_eye,
                                                       double reach = 4.5) const noexcept;
    [[nodiscard]] bool open_crafting_table(const BlockHit& target, Vec3d player_eye,
                                           CraftingGrid& grid, double reach = 5.0) const noexcept;
    // Inventory/world transactions are owned by the native core so Android and
    // headless tests use identical rollback and stale-target rules.
    [[nodiscard]] bool break_block(Inventory& inventory, std::int64_t x, std::int32_t y,
                                   std::int64_t z, BlockStateId expected_state,
                                   bool harvestable, BlockDrop* collected = nullptr);
    [[nodiscard]] bool place_selected_block(Inventory& inventory, std::int64_t x,
                                            std::int32_t y, std::int64_t z);
    [[nodiscard]] const std::vector<WorldBlockEdit>& edits() const noexcept { return edits_; }

    [[nodiscard]] bool raycast(const RaycastQuery& query, BlockHit& hit) const noexcept;
    // Half-open AABB query used by the player controller. Water and other
    // non-occluding materials do not block movement. Invalid or unbounded
    // query volumes and AABBs beyond the generated window fail closed (reported as intersecting).
    [[nodiscard]] bool intersects_solid_aabb(double min_x, double min_y, double min_z,
                                              double max_x, double max_y, double max_z) const noexcept;
    // Sweeps a half-open AABB through solid voxels. The deterministic resolution
    // order is X, then Z, then Y, allowing horizontal wall sliding before vertical
    // floor/ceiling resolution. Invalid requests return false; window edges are walls.
    [[nodiscard]] bool sweep_solid_aabb(double min_x, double min_y, double min_z,
                                        double max_x, double max_y, double max_z,
                                        double dx, double dy, double dz,
                                        VoxelSweepResult& result) const noexcept;
    [[nodiscard]] std::vector<TerrainVertex> build_mesh() const;
    [[nodiscard]] const std::array<BlockMaterial, kMaterialCount>& materials() const noexcept {
        return materials_;
    }

private:
    [[nodiscard]] world::ChunkColumn* find_column(std::int64_t chunk_x,
                                                   std::int64_t chunk_z) noexcept;
    [[nodiscard]] const world::ChunkColumn* find_column(std::int64_t chunk_x,
                                                         std::int64_t chunk_z) const noexcept;
    [[nodiscard]] static BlockStateId lookup_callback(const void* context,
                                                       std::int64_t x,
                                                       std::int64_t y,
                                                       std::int64_t z) noexcept;
    [[nodiscard]] static bool targetable_callback(BlockStateId state) noexcept;
    [[nodiscard]] bool locate_column(std::int64_t x, std::int64_t z,
                                     world::BlockAddress& address) const noexcept;
    void initialize_materials() noexcept;
    [[nodiscard]] bool generate_oak_tree_features();
    [[nodiscard]] bool write_generated_block(std::int64_t x, std::int32_t y,
                                             std::int64_t z, BlockStateId state) noexcept;

    std::uint64_t seed_{};
    world::ChunkPos center_{};
    SubChunkPool pool_{};
    generation::TerrainGenerator terrain_;
    std::array<std::unique_ptr<world::ChunkColumn>, kColumnCount> columns_{};
    std::array<BlockMaterial, kMaterialCount> materials_{};
    std::vector<WorldBlockEdit> edits_{};
    bool generated_{};
};

} // namespace mineshaft::game
