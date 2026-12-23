#pragma once

#include "mineshaft/core/types.hpp"

#include <array>
#include <cstddef>
#include <cstdint>

namespace mineshaft::game {

// Item identifiers intentionally match the initial stable terrain block IDs.
// Registry handles can replace these values only after a save-format migration.
enum class ItemId : std::uint16_t {
    None = 0U,
    Stone = 1U,
    Dirt = 2U,
    Grass = 3U,
    Sand = 4U,
    Snow = 5U,
    Sandstone = 6U,
    Cobblestone = 7U,
    Snowball = 8U,
    WoodenPickaxe = 9U,
    StonePickaxe = 10U,
    IronPickaxe = 11U,
    DiamondPickaxe = 12U,
    GoldPickaxe = 13U,
    CopperPickaxe = 14U,
    NetheritePickaxe = 15U,
    OakLog = 16U,
    OakPlanks = 17U,
    Stick = 18U,
    CraftingTable = 19U,
};

struct BlockDrop final {
    ItemId item{ItemId::None};
    std::uint16_t count{};
    friend constexpr bool operator==(const BlockDrop&, const BlockDrop&) noexcept = default;
};

struct ItemStack final {
    ItemId item{ItemId::None};
    std::uint16_t count{};
    // Remaining durability. Non-damageable items must keep this at zero.
    std::uint16_t durability{};
    friend constexpr bool operator==(const ItemStack&, const ItemStack&) noexcept = default;
};

enum class ToolDamageResult : std::uint8_t {
    NotTool = 0U,
    Damaged = 1U,
    Broken = 2U,
};

class Inventory final {
public:
    static constexpr std::size_t kSlotCount = 9U;
    static constexpr std::uint16_t kMaximumStack = 64U;
    using SlotArray = std::array<ItemStack, kSlotCount>;

    Inventory() noexcept;

    void reset_sandbox_loadout() noexcept;
    [[nodiscard]] bool add(ItemId item, std::uint16_t count = 1U) noexcept;
    [[nodiscard]] bool remove(ItemId item, std::uint16_t count = 1U) noexcept;
    // Slot-addressed stack operations used by crafting UI transactions.
    [[nodiscard]] bool remove_from_slot(std::size_t slot, std::uint16_t count,
                                        ItemStack& removed) noexcept;
    [[nodiscard]] bool add_to_slot(std::size_t slot, ItemId item,
                                   std::uint16_t count) noexcept;
    [[nodiscard]] bool consume_selected(std::uint16_t count = 1U) noexcept;
    [[nodiscard]] ToolDamageResult damage_selected_tool(std::uint16_t amount = 1U) noexcept;
    [[nodiscard]] bool select(std::size_t slot) noexcept;

    [[nodiscard]] std::size_t selected_slot() const noexcept { return selected_slot_; }
    [[nodiscard]] const ItemStack& selected_stack() const noexcept { return slots_[selected_slot_]; }
    [[nodiscard]] const SlotArray& slots() const noexcept { return slots_; }
    [[nodiscard]] std::uint32_t count(ItemId item) const noexcept;
    [[nodiscard]] bool restore(const SlotArray& slots, std::size_t selected_slot) noexcept;
    // Save formats before v5 stored item/count only. Upgrade legacy pickaxes to full durability.
    [[nodiscard]] bool restore_legacy(const SlotArray& slots, std::size_t selected_slot) noexcept;

    [[nodiscard]] static bool valid_item(ItemId item) noexcept;
    [[nodiscard]] static std::uint16_t maximum_stack_size(ItemId item) noexcept;
    [[nodiscard]] static std::uint16_t maximum_durability(ItemId item) noexcept;
    [[nodiscard]] static bool from_block(BlockStateId block, ItemId& item) noexcept;
    [[nodiscard]] static bool to_block(ItemId item, BlockStateId& block) noexcept;
    // Returns the normal survival drop for the current prototype block set.
    // A failed harvest produces no item; silk-touch/fortune are intentionally separate future rules.
    [[nodiscard]] static bool drop_for_block(BlockStateId block, bool harvestable,
                                             BlockDrop& drop) noexcept;

private:
    SlotArray slots_{};
    std::size_t selected_slot_{};
};

} // namespace mineshaft::game
