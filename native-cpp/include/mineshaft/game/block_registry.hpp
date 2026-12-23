#pragma once

#include "mineshaft/game/inventory.hpp"
#include "mineshaft/world/greedy_mesher.hpp"

#include <array>
#include <cstdint>
#include <span>
#include <string_view>

namespace mineshaft::game {

// Canonical world block-state IDs. Existing terrain IDs 0..7 are frozen;
// new states are append-only and intentionally do not mirror ItemId values.
enum class BlockId : BlockStateId {
    Air = 0U,
    Stone = 1U,
    Dirt = 2U,
    Grass = 3U,
    Sand = 4U,
    Snow = 5U,
    Sandstone = 6U,
    Water = 7U,
    OakLog = 8U,
    OakLeaves = 9U,
    CraftingTable = 10U,
};

inline constexpr std::size_t kBlockDefinitionCount = 11U;

enum BlockDefinitionFlags : std::uint16_t {
    BlockFlagNone = 0U,
    BlockFlagRenderable = 1U << 0U,
    BlockFlagSolid = 1U << 1U,
    BlockFlagOccludes = 1U << 2U,
    BlockFlagTargetable = 1U << 3U,
    BlockFlagReplaceable = 1U << 4U,
    BlockFlagFoliage = 1U << 5U,
};

struct BlockDefinition final {
    BlockId id{};
    std::string_view name{};
    float hardness{-1.0F};
    std::uint8_t minimum_tool_tier{};
    bool requires_tool{};
    ItemId drop_item{ItemId::None};
    std::uint16_t drop_count{};
    ItemId placement_item{ItemId::None};
    std::array<std::uint16_t, 3U> texture_layers{}; // top, side, bottom
    RenderPass render_pass{RenderPass::Opaque};
    std::uint8_t material_flags{};
    std::uint16_t flags{};

    [[nodiscard]] constexpr BlockStateId state_id() const noexcept {
        return static_cast<BlockStateId>(id);
    }
    [[nodiscard]] constexpr bool has_flag(BlockDefinitionFlags flag) const noexcept {
        return (flags & static_cast<std::uint16_t>(flag)) != 0U;
    }
    [[nodiscard]] constexpr bool mineable() const noexcept {
        return hardness >= 0.0F;
    }
};

[[nodiscard]] std::span<const BlockDefinition> block_definitions() noexcept;
[[nodiscard]] const BlockDefinition* block_definition(BlockStateId state) noexcept;
[[nodiscard]] const BlockDefinition* block_definition(BlockId id) noexcept;
[[nodiscard]] bool block_state_from_item(ItemId item, BlockStateId& state) noexcept;
[[nodiscard]] bool block_item_for_state(BlockStateId state, ItemId& item) noexcept;
[[nodiscard]] bool block_drop_for_state(BlockStateId state, bool harvestable,
                                         BlockDrop& drop) noexcept;
[[nodiscard]] BlockMaterial block_material(const BlockDefinition& definition) noexcept;

static_assert(static_cast<BlockStateId>(BlockId::Air) == 0U);
static_assert(static_cast<BlockStateId>(BlockId::Stone) == 1U);
static_assert(static_cast<BlockStateId>(BlockId::Dirt) == 2U);
static_assert(static_cast<BlockStateId>(BlockId::Grass) == 3U);
static_assert(static_cast<BlockStateId>(BlockId::Sand) == 4U);
static_assert(static_cast<BlockStateId>(BlockId::Snow) == 5U);
static_assert(static_cast<BlockStateId>(BlockId::Sandstone) == 6U);
static_assert(static_cast<BlockStateId>(BlockId::Water) == 7U);
static_assert(static_cast<BlockStateId>(BlockId::OakLog) == 8U);
static_assert(static_cast<BlockStateId>(BlockId::OakLeaves) == 9U);
static_assert(static_cast<BlockStateId>(BlockId::CraftingTable) == 10U);

} // namespace mineshaft::game
