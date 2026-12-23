#include "mineshaft/game/crafting.hpp"

#include <array>
#include <cstddef>
#include <cstdint>

namespace mineshaft::game {
namespace {

struct Recipe final {
    RecipeId id{};
    std::uint8_t width{};
    std::uint8_t height{};
    std::array<ItemId, 9U> pattern{};
    ItemId output{ItemId::None};
    std::uint16_t output_count{};
    bool mirror{};
};

constexpr std::array<Recipe, 5U> kRecipes{{
    {RecipeId::OakPlanks, 1U, 1U,
     {ItemId::OakLog}, ItemId::OakPlanks, 4U, false},
    {RecipeId::Sticks, 1U, 2U,
     {ItemId::OakPlanks, ItemId::OakPlanks}, ItemId::Stick, 4U, false},
    {RecipeId::CraftingTable, 2U, 2U,
     {ItemId::OakPlanks, ItemId::OakPlanks,
      ItemId::OakPlanks, ItemId::OakPlanks}, ItemId::CraftingTable, 1U, false},
    {RecipeId::WoodenPickaxe, 3U, 3U,
     {ItemId::OakPlanks, ItemId::OakPlanks, ItemId::OakPlanks,
      ItemId::None, ItemId::Stick, ItemId::None,
      ItemId::None, ItemId::Stick, ItemId::None}, ItemId::WoodenPickaxe, 1U, true},
    {RecipeId::StonePickaxe, 3U, 3U,
     {ItemId::Cobblestone, ItemId::Cobblestone, ItemId::Cobblestone,
      ItemId::None, ItemId::Stick, ItemId::None,
      ItemId::None, ItemId::Stick, ItemId::None}, ItemId::StonePickaxe, 1U, true},
}};

[[nodiscard]] bool match_at(const Recipe& recipe, const CraftingGrid& grid,
                            std::uint8_t offset_x, std::uint8_t offset_y,
                            bool mirrored, CraftingMatch& output) noexcept {
    const auto dimension = grid.dimension();
    const auto& slots = grid.slots();
    output = CraftingMatch{};
    output.recipe = recipe.id;
    output.output = ItemStack{recipe.output, recipe.output_count,
                              Inventory::maximum_durability(recipe.output)};

    for (std::uint8_t y = 0U; y < dimension; ++y) {
        for (std::uint8_t x = 0U; x < dimension; ++x) {
            const auto slot_index = static_cast<std::size_t>(y) * dimension + x;
            ItemId expected = ItemId::None;
            if (x >= offset_x && y >= offset_y &&
                x < static_cast<std::uint8_t>(offset_x + recipe.width) &&
                y < static_cast<std::uint8_t>(offset_y + recipe.height)) {
                const auto local_x = static_cast<std::uint8_t>(x - offset_x);
                const auto local_y = static_cast<std::uint8_t>(y - offset_y);
                const auto pattern_x = mirrored
                    ? static_cast<std::uint8_t>(recipe.width - 1U - local_x)
                    : local_x;
                const auto pattern_index = static_cast<std::size_t>(local_y) * recipe.width + pattern_x;
                expected = recipe.pattern[pattern_index];
            }

            const auto& actual = slots[slot_index];
            if (expected == ItemId::None) {
                if (actual.item != ItemId::None) return false;
                continue;
            }
            if (actual.item != expected || actual.count == 0U) return false;
            output.consume[slot_index] = 1U;
        }
    }

    for (std::size_t index = grid.active_slot_count(); index < CraftingGrid::kMaximumSlots; ++index) {
        if (slots[index].item != ItemId::None) return false;
    }
    return true;
}

} // namespace

CraftingGrid::CraftingGrid(CraftingGridSize size) noexcept
    : dimension_(static_cast<std::uint8_t>(size)) {
    if (dimension_ != 2U && dimension_ != 3U) dimension_ = 2U;
}

bool CraftingGrid::set_slot(std::size_t index, ItemId item, std::uint16_t count) noexcept {
    if (index >= active_slot_count()) return false;
    if (item == ItemId::None) {
        if (count != 0U) return false;
        slots_[index] = ItemStack{};
        return true;
    }
    if (!Inventory::valid_item(item) || count == 0U ||
        count > Inventory::maximum_stack_size(item) ||
        Inventory::maximum_durability(item) != 0U) return false;
    slots_[index] = ItemStack{item, count, 0U};
    return true;
}

bool CraftingGrid::set_slot(std::size_t index, const ItemStack& stack) noexcept {
    if (index >= active_slot_count()) return false;
    if (stack.item == ItemId::None) {
        if (stack.count != 0U || stack.durability != 0U) return false;
        slots_[index] = ItemStack{};
        return true;
    }
    if (!Inventory::valid_item(stack.item) || stack.count == 0U ||
        stack.count > Inventory::maximum_stack_size(stack.item) || stack.durability != 0U ||
        Inventory::maximum_durability(stack.item) != 0U) return false;
    slots_[index] = stack;
    return true;
}

bool CraftingGrid::clear_slot(std::size_t index) noexcept {
    if (index >= active_slot_count()) return false;
    slots_[index] = ItemStack{};
    return true;
}

bool CraftingGrid::clear() noexcept {
    slots_ = SlotArray{};
    return true;
}

bool CraftingGrid::restore(const SlotArray& candidate) noexcept {
    for (std::size_t index = 0U; index < candidate.size(); ++index) {
        const auto& slot = candidate[index];
        if (index >= active_slot_count()) {
            if (slot != ItemStack{}) return false;
            continue;
        }
        if (slot.item == ItemId::None) {
            if (slot != ItemStack{}) return false;
            continue;
        }
        if (!Inventory::valid_item(slot.item) || slot.count == 0U ||
            slot.count > Inventory::maximum_stack_size(slot.item) || slot.durability != 0U ||
            Inventory::maximum_durability(slot.item) != 0U) return false;
    }
    slots_ = candidate;
    return true;
}

bool CraftingGrid::consume(const std::array<std::uint16_t, kMaximumSlots>& amounts) noexcept {
    for (std::size_t index = 0U; index < amounts.size(); ++index) {
        if (amounts[index] == 0U) continue;
        if (index >= active_slot_count() || slots_[index].item == ItemId::None ||
            slots_[index].count < amounts[index]) return false;
    }
    for (std::size_t index = 0U; index < amounts.size(); ++index) {
        if (amounts[index] == 0U) continue;
        slots_[index].count = static_cast<std::uint16_t>(slots_[index].count - amounts[index]);
        if (slots_[index].count == 0U) slots_[index] = ItemStack{};
    }
    return true;
}

bool RecipeBook::match(const CraftingGrid& grid, CraftingMatch& result) noexcept {
    result = CraftingMatch{};
    const auto dimension = grid.dimension();
    for (const auto& recipe : kRecipes) {
        if (recipe.width > dimension || recipe.height > dimension) continue;
        const auto max_x = static_cast<std::uint8_t>(dimension - recipe.width);
        const auto max_y = static_cast<std::uint8_t>(dimension - recipe.height);
        for (std::uint8_t y = 0U; y <= max_y; ++y) {
            for (std::uint8_t x = 0U; x <= max_x; ++x) {
                if (match_at(recipe, grid, x, y, false, result)) return true;
                if (recipe.mirror && match_at(recipe, grid, x, y, true, result)) return true;
            }
        }
    }
    result = CraftingMatch{};
    return false;
}

CraftResult craft_one(CraftingGrid& grid, Inventory& inventory,
                      CraftingMatch* crafted) noexcept {
    CraftingMatch match_result{};
    if (!RecipeBook::match(grid, match_result)) return CraftResult::NoRecipe;
    if (!inventory.add(match_result.output.item, match_result.output.count)) {
        return CraftResult::InventoryFull;
    }
    if (!grid.consume(match_result.consume)) {
        (void)inventory.remove(match_result.output.item, match_result.output.count);
        return CraftResult::InvalidState;
    }
    if (crafted != nullptr) *crafted = match_result;
    return CraftResult::Crafted;
}

CraftingSessionSnapshot CraftingSession::snapshot() const noexcept {
    return CraftingSessionSnapshot{mode_, grid_.dimension(), grid_.slots()};
}

bool CraftingSession::restore(const CraftingSessionSnapshot& candidate,
                              bool station_valid) noexcept {
    if (candidate.mode > CraftingMode::Stashed ||
        (candidate.dimension != 2U && candidate.dimension != 3U)) return false;
    if (candidate.mode == CraftingMode::Closed) {
        if (candidate.dimension != 2U || candidate.slots != CraftingGrid::SlotArray{}) return false;
    } else if (candidate.mode == CraftingMode::Player) {
        if (candidate.dimension != 2U) return false;
    } else if (candidate.dimension != 3U) {
        return false;
    }
    CraftingGrid candidate_grid{candidate.dimension == 3U
        ? CraftingGridSize::CraftingTable : CraftingGridSize::Player};
    if (!candidate_grid.restore(candidate.slots)) return false;
    grid_ = candidate_grid;
    mode_ = candidate.mode;
    if (mode_ == CraftingMode::Station && !station_valid) mode_ = CraftingMode::Recovery;
    return true;
}

bool CraftingSession::open_player() noexcept {
    if (mode_ != CraftingMode::Closed) return false;
    grid_ = CraftingGrid{CraftingGridSize::Player};
    mode_ = CraftingMode::Player;
    return true;
}

bool CraftingSession::open_station(bool station_valid) noexcept {
    if (mode_ != CraftingMode::Closed || !station_valid) return false;
    grid_ = CraftingGrid{CraftingGridSize::CraftingTable};
    mode_ = CraftingMode::Station;
    return true;
}

bool CraftingSession::resume_recovery() noexcept {
    if (mode_ != CraftingMode::Stashed) return false;
    mode_ = CraftingMode::Recovery;
    return true;
}

bool CraftingSession::suspend_recovery() noexcept {
    if (mode_ != CraftingMode::Recovery) return false;
    mode_ = CraftingMode::Stashed;
    return true;
}

SessionResult CraftingSession::return_grid(Inventory& inventory) noexcept {
    Inventory candidate{};
    if (!candidate.restore(inventory.slots(), inventory.selected_slot())) {
        return SessionResult::InventoryFull;
    }
    for (std::size_t index = 0U; index < grid_.active_slot_count(); ++index) {
        const auto& stack = grid_.slots()[index];
        if (stack.item == ItemId::None) continue;
        if (!candidate.add(stack.item, stack.count)) return SessionResult::InventoryFull;
    }
    if (!inventory.restore(candidate.slots(), candidate.selected_slot())) {
        return SessionResult::InventoryFull;
    }
    (void)grid_.clear();
    return SessionResult::Ok;
}

SessionResult CraftingSession::close(Inventory& inventory) noexcept {
    if (mode_ == CraftingMode::Closed) return SessionResult::Closed;
    const auto result = return_grid(inventory);
    if (result != SessionResult::Ok) return result;
    mode_ = CraftingMode::Closed;
    return SessionResult::Ok;
}

SessionResult CraftingSession::refresh_station(bool station_valid, Inventory& inventory) noexcept {
    if (mode_ != CraftingMode::Station || station_valid) return SessionResult::Ok;
    const auto result = return_grid(inventory);
    // The station UI exits even when inventory is full. Recovery preserves the
    // exact 3x3 grid until the player can make room and return its contents.
    if (result == SessionResult::Ok) {
        grid_ = CraftingGrid{CraftingGridSize::Player};
        mode_ = CraftingMode::Player;
        return SessionResult::StaleStation;
    }
    mode_ = CraftingMode::Recovery;
    return result;
}

SessionResult CraftingSession::move_inventory_to_grid(Inventory& inventory,
    std::size_t inventory_slot, std::size_t grid_slot, std::uint16_t count) noexcept {
    if (!is_open()) return SessionResult::Closed;
    if (inventory_slot >= Inventory::kSlotCount || grid_slot >= grid_.active_slot_count())
        return SessionResult::InvalidSlot;
    if (count == 0U) return SessionResult::InvalidCount;

    const auto& source = inventory.slots()[inventory_slot];
    if (source.item == ItemId::None || source.count < count ||
        Inventory::maximum_durability(source.item) != 0U) return SessionResult::InvalidCount;
    const auto& target = grid_.slots()[grid_slot];
    if (target.item != ItemId::None && target.item != source.item)
        return SessionResult::IncompatibleStack;
    const auto target_count = static_cast<std::uint32_t>(target.count) + count;
    if (target_count > Inventory::maximum_stack_size(source.item))
        return SessionResult::IncompatibleStack;

    auto inventory_candidate = inventory.slots();
    auto grid_candidate = grid_.slots();
    inventory_candidate[inventory_slot].count = static_cast<std::uint16_t>(source.count - count);
    if (inventory_candidate[inventory_slot].count == 0U)
        inventory_candidate[inventory_slot] = ItemStack{};
    grid_candidate[grid_slot] = ItemStack{source.item, static_cast<std::uint16_t>(target_count), 0U};

    Inventory validated_inventory{};
    CraftingGrid validated_grid{grid_.dimension() == 3U
        ? CraftingGridSize::CraftingTable : CraftingGridSize::Player};
    if (!validated_inventory.restore(inventory_candidate, inventory.selected_slot()) ||
        !validated_grid.restore(grid_candidate)) return SessionResult::InvalidCount;
    if (!inventory.restore(inventory_candidate, inventory.selected_slot()) ||
        !grid_.restore(grid_candidate)) return SessionResult::InvalidCount;
    return SessionResult::Ok;
}

SessionResult CraftingSession::move_grid_to_inventory(Inventory& inventory,
    std::size_t grid_slot, std::uint16_t count) noexcept {
    if (!is_open()) return SessionResult::Closed;
    if (grid_slot >= grid_.active_slot_count()) return SessionResult::InvalidSlot;
    if (count == 0U || grid_.slots()[grid_slot].item == ItemId::None ||
        grid_.slots()[grid_slot].count < count) return SessionResult::InvalidCount;

    Inventory candidate{};
    if (!candidate.restore(inventory.slots(), inventory.selected_slot()))
        return SessionResult::InvalidCount;
    const auto stack = grid_.slots()[grid_slot];
    if (!candidate.add(stack.item, count)) return SessionResult::InventoryFull;
    auto grid_candidate = grid_.slots();
    grid_candidate[grid_slot].count = static_cast<std::uint16_t>(stack.count - count);
    if (grid_candidate[grid_slot].count == 0U) grid_candidate[grid_slot] = ItemStack{};
    CraftingGrid validated_grid{grid_.dimension() == 3U
        ? CraftingGridSize::CraftingTable : CraftingGridSize::Player};
    if (!validated_grid.restore(grid_candidate)) return SessionResult::InvalidCount;
    if (!inventory.restore(candidate.slots(), candidate.selected_slot()) ||
        !grid_.restore(grid_candidate)) return SessionResult::InvalidCount;
    return SessionResult::Ok;
}

SessionResult CraftingSession::craft(Inventory& inventory, CraftingMatch* crafted) noexcept {
    if (!is_open()) return SessionResult::Closed;
    if (mode_ == CraftingMode::Recovery) return SessionResult::StaleStation;
    const auto result = craft_one(grid_, inventory, crafted);
    if (result == CraftResult::Crafted) return SessionResult::Ok;
    if (result == CraftResult::NoRecipe) return SessionResult::NoRecipe;
    if (result == CraftResult::InventoryFull) return SessionResult::InventoryFull;
    return SessionResult::InvalidCount;
}

} // namespace mineshaft::game
