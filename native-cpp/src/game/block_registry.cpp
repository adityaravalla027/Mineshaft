#include "mineshaft/game/block_registry.hpp"

#include <array>
#include <cstddef>

namespace mineshaft::game {
namespace {
constexpr std::uint16_t kOpaqueSolid = BlockFlagRenderable | BlockFlagSolid |
    BlockFlagOccludes | BlockFlagTargetable;
constexpr std::uint16_t kSolidNonOccluding = BlockFlagRenderable | BlockFlagSolid |
    BlockFlagTargetable;
constexpr std::uint16_t kTransparentFluid = BlockFlagRenderable | BlockFlagReplaceable |
    BlockFlagTargetable;
constexpr std::uint8_t kOpaqueMaterial = MaterialRenderable | MaterialOccludes;
constexpr std::uint8_t kFoliageMaterial = MaterialRenderable | MaterialTwoSided;
constexpr std::uint8_t kWaterMaterial = MaterialRenderable;

constexpr std::array<BlockDefinition, kBlockDefinitionCount> kDefinitions{{
    {BlockId::Air, "air", -1.0F, 0U, false, ItemId::None, 0U, ItemId::None,
     {0U, 0U, 0U}, RenderPass::Opaque, 0U, BlockFlagReplaceable},
    {BlockId::Stone, "stone", 1.5F, 1U, true, ItemId::Cobblestone, 1U, ItemId::Stone,
     {1U, 1U, 1U}, RenderPass::Opaque, kOpaqueMaterial, kOpaqueSolid},
    {BlockId::Dirt, "dirt", 0.5F, 0U, false, ItemId::Dirt, 1U, ItemId::Dirt,
     {2U, 2U, 2U}, RenderPass::Opaque, kOpaqueMaterial, kOpaqueSolid},
    {BlockId::Grass, "grass_block", 0.6F, 0U, false, ItemId::Dirt, 1U, ItemId::Grass,
     {3U, 2U, 2U}, RenderPass::Opaque, kOpaqueMaterial, kOpaqueSolid},
    {BlockId::Sand, "sand", 0.5F, 0U, false, ItemId::Sand, 1U, ItemId::Sand,
     {4U, 4U, 4U}, RenderPass::Opaque, kOpaqueMaterial, kOpaqueSolid},
    {BlockId::Snow, "snow_block", 0.2F, 0U, false, ItemId::Snowball, 4U, ItemId::Snow,
     {5U, 5U, 5U}, RenderPass::Opaque, kOpaqueMaterial, kOpaqueSolid},
    {BlockId::Sandstone, "sandstone", 0.8F, 1U, true, ItemId::Sandstone, 1U,
     ItemId::Sandstone, {6U, 6U, 6U}, RenderPass::Opaque, kOpaqueMaterial, kOpaqueSolid},
    {BlockId::Water, "water", -1.0F, 0U, false, ItemId::None, 0U, ItemId::None,
     {7U, 7U, 7U}, RenderPass::Translucent, kWaterMaterial, kTransparentFluid},
    {BlockId::OakLog, "oak_log", 2.0F, 0U, false, ItemId::OakLog, 1U, ItemId::OakLog,
     {11U, 12U, 11U}, RenderPass::Opaque, kOpaqueMaterial, kOpaqueSolid},
    {BlockId::OakLeaves, "oak_leaves", 0.2F, 0U, false, ItemId::None, 0U,
     ItemId::None, {13U, 13U, 13U}, RenderPass::Cutout, kFoliageMaterial,
     static_cast<std::uint16_t>(kSolidNonOccluding | BlockFlagFoliage)},
    {BlockId::CraftingTable, "crafting_table", 2.5F, 0U, false,
     ItemId::CraftingTable, 1U, ItemId::CraftingTable,
     {14U, 15U, 16U}, RenderPass::Opaque, kOpaqueMaterial, kOpaqueSolid},
}};

} // namespace

std::span<const BlockDefinition> block_definitions() noexcept {
    return kDefinitions;
}

const BlockDefinition* block_definition(BlockStateId state) noexcept {
    if (state >= kDefinitions.size()) return nullptr;
    const auto& definition = kDefinitions[static_cast<std::size_t>(state)];
    return definition.state_id() == state ? &definition : nullptr;
}

const BlockDefinition* block_definition(BlockId id) noexcept {
    return block_definition(static_cast<BlockStateId>(id));
}

bool block_state_from_item(ItemId item, BlockStateId& state) noexcept {
    for (const auto& definition : kDefinitions) {
        if (definition.placement_item == item && item != ItemId::None) {
            state = definition.state_id();
            return true;
        }
    }
    return false;
}

bool block_item_for_state(BlockStateId state, ItemId& item) noexcept {
    item = ItemId::None;
    const auto* definition = block_definition(state);
    if (definition == nullptr || definition->placement_item == ItemId::None) return false;
    item = definition->placement_item;
    return true;
}

bool block_drop_for_state(BlockStateId state, bool harvestable, BlockDrop& drop) noexcept {
    drop = BlockDrop{};
    if (!harvestable) return false;
    const auto* definition = block_definition(state);
    if (definition == nullptr || definition->drop_item == ItemId::None ||
        definition->drop_count == 0U) return false;
    drop = BlockDrop{definition->drop_item, definition->drop_count};
    return true;
}

BlockMaterial block_material(const BlockDefinition& definition) noexcept {
    return BlockMaterial{definition.texture_layers, definition.render_pass,
                         definition.material_flags};
}

} // namespace mineshaft::game
