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
};

struct ItemStack final {
    ItemId item{ItemId::None};
    std::uint16_t count{};
    friend constexpr bool operator==(const ItemStack&, const ItemStack&) noexcept = default;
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
    [[nodiscard]] bool consume_selected(std::uint16_t count = 1U) noexcept;
    [[nodiscard]] bool select(std::size_t slot) noexcept;

    [[nodiscard]] std::size_t selected_slot() const noexcept { return selected_slot_; }
    [[nodiscard]] const ItemStack& selected_stack() const noexcept { return slots_[selected_slot_]; }
    [[nodiscard]] const SlotArray& slots() const noexcept { return slots_; }
    [[nodiscard]] std::uint32_t count(ItemId item) const noexcept;
    [[nodiscard]] bool restore(const SlotArray& slots, std::size_t selected_slot) noexcept;

    [[nodiscard]] static bool valid_item(ItemId item) noexcept;
    [[nodiscard]] static bool from_block(BlockStateId block, ItemId& item) noexcept;
    [[nodiscard]] static bool to_block(ItemId item, BlockStateId& block) noexcept;

private:
    SlotArray slots_{};
    std::size_t selected_slot_{};
};

} // namespace mineshaft::game
