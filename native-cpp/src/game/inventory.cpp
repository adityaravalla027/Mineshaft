#include "mineshaft/game/inventory.hpp"
#include "mineshaft/game/block_registry.hpp"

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
        {ItemId::WoodenPickaxe, 1U, maximum_durability(ItemId::WoodenPickaxe)},
        {ItemId::None, 0U}, {ItemId::None, 0U},
    }};
    selected_slot_ = 1U;
}

bool Inventory::valid_item(ItemId item) noexcept {
    const auto raw = static_cast<std::uint16_t>(item);
    return raw >= static_cast<std::uint16_t>(ItemId::Stone) &&
           raw <= static_cast<std::uint16_t>(ItemId::CraftingTable);
}

std::uint16_t Inventory::maximum_durability(ItemId item) noexcept {
    switch (item) {
    case ItemId::WoodenPickaxe: return 59U;
    case ItemId::GoldPickaxe: return 32U;
    case ItemId::StonePickaxe: return 131U;
    case ItemId::CopperPickaxe: return 190U;
    case ItemId::IronPickaxe: return 250U;
    case ItemId::DiamondPickaxe: return 1561U;
    case ItemId::NetheritePickaxe: return 2031U;
    case ItemId::None:
    case ItemId::Stone:
    case ItemId::Dirt:
    case ItemId::Grass:
    case ItemId::Sand:
    case ItemId::Snow:
    case ItemId::Sandstone:
    case ItemId::Cobblestone:
    case ItemId::Snowball:
    default: return 0U;
    }
}

std::uint16_t Inventory::maximum_stack_size(ItemId item) noexcept {
    switch (item) {
    case ItemId::WoodenPickaxe:
    case ItemId::GoldPickaxe:
    case ItemId::StonePickaxe:
    case ItemId::CopperPickaxe:
    case ItemId::IronPickaxe:
    case ItemId::DiamondPickaxe:
    case ItemId::NetheritePickaxe:
        return 1U;
    case ItemId::Stone:
    case ItemId::Dirt:
    case ItemId::Grass:
    case ItemId::Sand:
    case ItemId::Snow:
    case ItemId::Sandstone:
    case ItemId::Cobblestone:
    case ItemId::Snowball:
    case ItemId::OakLog:
    case ItemId::OakPlanks:
    case ItemId::Stick:
    case ItemId::CraftingTable:
        return kMaximumStack;
    case ItemId::None:
    default:
        return 0U;
    }
}

bool Inventory::from_block(BlockStateId block, ItemId& item) noexcept {
    return block_item_for_state(block, item);
}

bool Inventory::to_block(ItemId item, BlockStateId& block) noexcept {
    return block_state_from_item(item, block);
}

bool Inventory::drop_for_block(BlockStateId block, bool harvestable, BlockDrop& drop) noexcept {
    return block_drop_for_state(block, harvestable, drop);
}

bool Inventory::add(ItemId item, std::uint16_t count_to_add) noexcept {
    if (!valid_item(item) || count_to_add == 0U) return false;
    const auto stack_limit = maximum_stack_size(item);
    if (stack_limit == 0U) return false;
    std::uint32_t capacity = 0U;
    for (const auto& slot : slots_) {
        if (slot.item == item) capacity += stack_limit - slot.count;
        else if (slot.item == ItemId::None) capacity += stack_limit;
    }
    if (capacity < count_to_add) return false;

    std::uint16_t remaining = count_to_add;
    for (auto& slot : slots_) {
        if (slot.item != item) continue;
        const auto room = static_cast<std::uint16_t>(stack_limit - slot.count);
        const auto moved = std::min(room, remaining);
        slot.count = static_cast<std::uint16_t>(slot.count + moved);
        remaining = static_cast<std::uint16_t>(remaining - moved);
        if (remaining == 0U) return true;
    }
    for (auto& slot : slots_) {
        if (slot.item != ItemId::None) continue;
        const auto moved = std::min(stack_limit, remaining);
        slot = ItemStack{item, moved, maximum_durability(item)};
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
        if (slot.count == 0U) slot = ItemStack{};
        if (remaining == 0U) return true;
    }
    return remaining == 0U;
}

bool Inventory::remove_from_slot(std::size_t slot_index, std::uint16_t count_to_remove,
                                 ItemStack& removed) noexcept {
    removed = ItemStack{};
    if (slot_index >= slots_.size() || count_to_remove == 0U) return false;
    auto& slot = slots_[slot_index];
    if (slot.item == ItemId::None || slot.count < count_to_remove ||
        maximum_durability(slot.item) != 0U || slot.durability != 0U) return false;
    removed = ItemStack{slot.item, count_to_remove, 0U};
    slot.count = static_cast<std::uint16_t>(slot.count - count_to_remove);
    if (slot.count == 0U) slot = ItemStack{};
    return true;
}

bool Inventory::add_to_slot(std::size_t slot_index, ItemId item,
                            std::uint16_t count_to_add) noexcept {
    if (slot_index >= slots_.size() || !valid_item(item) || count_to_add == 0U ||
        maximum_durability(item) != 0U) return false;
    auto& slot = slots_[slot_index];
    if (slot.item != ItemId::None && slot.item != item) return false;
    const auto current = slot.item == ItemId::None ? 0U : slot.count;
    const auto maximum = maximum_stack_size(item);
    if (maximum == 0U || count_to_add > maximum - current) return false;
    slot = ItemStack{item, static_cast<std::uint16_t>(current + count_to_add), 0U};
    return true;
}

bool Inventory::consume_selected(std::uint16_t count_to_remove) noexcept {
    if (count_to_remove == 0U || slots_[selected_slot_].item == ItemId::None ||
        slots_[selected_slot_].count < count_to_remove) return false;
    auto& slot = slots_[selected_slot_];
    slot.count = static_cast<std::uint16_t>(slot.count - count_to_remove);
    if (slot.count == 0U) slot = ItemStack{};
    return true;
}

ToolDamageResult Inventory::damage_selected_tool(std::uint16_t amount) noexcept {
    auto& slot = slots_[selected_slot_];
    const auto maximum = maximum_durability(slot.item);
    if (amount == 0U || maximum == 0U || slot.count != 1U ||
        slot.durability == 0U || slot.durability > maximum) {
        return ToolDamageResult::NotTool;
    }
    if (amount >= slot.durability) {
        slot = ItemStack{};
        return ToolDamageResult::Broken;
    }
    slot.durability = static_cast<std::uint16_t>(slot.durability - amount);
    return ToolDamageResult::Damaged;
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
            if (slot.count != 0U || slot.durability != 0U) return false;
            continue;
        }
        if (!valid_item(slot.item) || slot.count == 0U ||
            slot.count > maximum_stack_size(slot.item)) return false;
        const auto max_durability = maximum_durability(slot.item);
        if (max_durability == 0U) {
            if (slot.durability != 0U) return false;
        } else if (slot.count != 1U || slot.durability == 0U ||
                   slot.durability > max_durability) {
            return false;
        }
    }
    slots_ = candidate;
    selected_slot_ = selected_slot;
    return true;
}

bool Inventory::restore_legacy(const SlotArray& candidate, std::size_t selected_slot) noexcept {
    auto upgraded = candidate;
    for (auto& slot : upgraded) {
        if (slot.item == ItemId::None) {
            slot.durability = 0U;
            continue;
        }
        slot.durability = maximum_durability(slot.item);
    }
    return restore(upgraded, selected_slot);
}

} // namespace mineshaft::game
