#include "mineshaft/game/inventory.hpp"

#include <algorithm>
#include <limits>

namespace mineshaft::game {

Inventory::Inventory() noexcept {
    reset_sandbox_loadout();
}

void Inventory::reset_sandbox_loadout() noexcept {
    slots_ = SlotArray{{
        {ItemId::Stone, 32U}, {ItemId::Dirt, 64U}, {ItemId::Grass, 32U},
        {ItemId::Sand, 32U}, {ItemId::Snow, 32U}, {ItemId::Sandstone, 32U},
        {ItemId::None, 0U}, {ItemId::None, 0U}, {ItemId::None, 0U},
    }};
    selected_slot_ = 1U;
}

bool Inventory::valid_item(ItemId item) noexcept {
    const auto raw = static_cast<std::uint16_t>(item);
    return raw >= static_cast<std::uint16_t>(ItemId::Stone) &&
           raw <= static_cast<std::uint16_t>(ItemId::Sandstone);
}

bool Inventory::from_block(BlockStateId block, ItemId& item) noexcept {
    if (block < static_cast<BlockStateId>(ItemId::Stone) ||
        block > static_cast<BlockStateId>(ItemId::Sandstone)) return false;
    item = static_cast<ItemId>(block);
    return true;
}

bool Inventory::to_block(ItemId item, BlockStateId& block) noexcept {
    if (!valid_item(item)) return false;
    block = static_cast<BlockStateId>(item);
    return true;
}

bool Inventory::add(ItemId item, std::uint16_t count_to_add) noexcept {
    if (!valid_item(item) || count_to_add == 0U) return false;
    std::uint32_t capacity = 0U;
    for (const auto& slot : slots_) {
        if (slot.item == item) capacity += kMaximumStack - slot.count;
        else if (slot.item == ItemId::None) capacity += kMaximumStack;
    }
    if (capacity < count_to_add) return false;

    std::uint16_t remaining = count_to_add;
    for (auto& slot : slots_) {
        if (slot.item != item) continue;
        const auto room = static_cast<std::uint16_t>(kMaximumStack - slot.count);
        const auto moved = std::min(room, remaining);
        slot.count = static_cast<std::uint16_t>(slot.count + moved);
        remaining = static_cast<std::uint16_t>(remaining - moved);
        if (remaining == 0U) return true;
    }
    for (auto& slot : slots_) {
        if (slot.item != ItemId::None) continue;
        const auto moved = std::min(kMaximumStack, remaining);
        slot = ItemStack{item, moved};
        remaining = static_cast<std::uint16_t>(remaining - moved);
        if (remaining == 0U) return true;
    }
    return remaining == 0U;
}

bool Inventory::remove(ItemId item, std::uint16_t count_to_remove) noexcept {
    if (!valid_item(item) || count_to_remove == 0U || count(item) < count_to_remove) return false;
    std::uint16_t remaining = count_to_remove;
    for (auto& slot : slots_) {
        if (slot.item != item) continue;
        const auto moved = std::min(slot.count, remaining);
        slot.count = static_cast<std::uint16_t>(slot.count - moved);
        remaining = static_cast<std::uint16_t>(remaining - moved);
        if (slot.count == 0U) slot.item = ItemId::None;
        if (remaining == 0U) return true;
    }
    return remaining == 0U;
}

bool Inventory::consume_selected(std::uint16_t count_to_remove) noexcept {
    if (count_to_remove == 0U || slots_[selected_slot_].item == ItemId::None ||
        slots_[selected_slot_].count < count_to_remove) return false;
    auto& slot = slots_[selected_slot_];
    slot.count = static_cast<std::uint16_t>(slot.count - count_to_remove);
    if (slot.count == 0U) slot.item = ItemId::None;
    return true;
}

bool Inventory::select(std::size_t slot) noexcept {
    if (slot >= kSlotCount) return false;
    selected_slot_ = slot;
    return true;
}

std::uint32_t Inventory::count(ItemId item) const noexcept {
    if (item == ItemId::None) return 0U;
    std::uint32_t total = 0U;
    for (const auto& slot : slots_) {
        if (slot.item == item) total += slot.count;
    }
    return total;
}

bool Inventory::restore(const SlotArray& candidate, std::size_t selected_slot) noexcept {
    if (selected_slot >= kSlotCount) return false;
    for (const auto& slot : candidate) {
        if (slot.item == ItemId::None) {
            if (slot.count != 0U) return false;
        } else if (!valid_item(slot.item) || slot.count == 0U || slot.count > kMaximumStack) {
            return false;
        }
    }
    slots_ = candidate;
    selected_slot_ = selected_slot;
    return true;
}

} // namespace mineshaft::game
