#pragma once

#include "mineshaft/game/inventory.hpp"

#include <array>
#include <cstddef>
#include <cstdint>

namespace mineshaft::game {

enum class CraftingGridSize : std::uint8_t {
    Player = 2U,
    CraftingTable = 3U,
};

enum class RecipeId : std::uint8_t {
    OakPlanks = 1U,
    Sticks = 2U,
    CraftingTable = 3U,
    WoodenPickaxe = 4U,
    StonePickaxe = 5U,
};

struct CraftingMatch final {
    RecipeId recipe{RecipeId::OakPlanks};
    ItemStack output{};
    std::array<std::uint16_t, 9U> consume{};
    friend constexpr bool operator==(const CraftingMatch&, const CraftingMatch&) noexcept = default;
};

class CraftingGrid final {
public:
    static constexpr std::size_t kMaximumSlots = 9U;
    using SlotArray = std::array<ItemStack, kMaximumSlots>;

    explicit CraftingGrid(CraftingGridSize size = CraftingGridSize::Player) noexcept;

    [[nodiscard]] std::uint8_t dimension() const noexcept { return dimension_; }
    [[nodiscard]] std::size_t active_slot_count() const noexcept {
        return static_cast<std::size_t>(dimension_) * static_cast<std::size_t>(dimension_);
    }
    [[nodiscard]] const SlotArray& slots() const noexcept { return slots_; }
    [[nodiscard]] bool set_slot(std::size_t index, ItemId item, std::uint16_t count = 1U) noexcept;
    [[nodiscard]] bool set_slot(std::size_t index, const ItemStack& stack) noexcept;
    [[nodiscard]] bool clear_slot(std::size_t index) noexcept;
    [[nodiscard]] bool clear() noexcept;
    [[nodiscard]] bool restore(const SlotArray& candidate) noexcept;
    [[nodiscard]] bool consume(const std::array<std::uint16_t, kMaximumSlots>& amounts) noexcept;

private:
    std::uint8_t dimension_{2U};
    SlotArray slots_{};
};

enum class CraftResult : std::uint8_t {
    Crafted = 0U,
    NoRecipe = 1U,
    InventoryFull = 2U,
    InvalidState = 3U,
};

class RecipeBook final {
public:
    // Matching is deterministic. Shaped recipes may be translated within the
    // grid and mirrored horizontally where the recipe permits it.
    [[nodiscard]] static bool match(const CraftingGrid& grid,
                                    CraftingMatch& result) noexcept;
};

// Preview and execution are separate: match() never mutates state. craft_one()
// first reserves output capacity, then consumes ingredients, and rolls back
// the output if the grid transaction unexpectedly fails.
[[nodiscard]] CraftResult craft_one(CraftingGrid& grid, Inventory& inventory,
                                    CraftingMatch* crafted = nullptr) noexcept;

enum class CraftingMode : std::uint8_t {
    Closed = 0U,
    Player = 1U,
    Station = 2U,
    Recovery = 3U,
    Stashed = 4U,
};

enum class SessionResult : std::uint8_t {
    Ok = 0U,
    Closed = 1U,
    InvalidSlot = 2U,
    InvalidCount = 3U,
    IncompatibleStack = 4U,
    InventoryFull = 5U,
    NoRecipe = 6U,
    StaleStation = 7U,
};

struct CraftingSessionSnapshot final {
    CraftingMode mode{CraftingMode::Closed};
    std::uint8_t dimension{2U};
    CraftingGrid::SlotArray slots{};
    friend constexpr bool operator==(const CraftingSessionSnapshot&,
                                     const CraftingSessionSnapshot&) noexcept = default;
};

// Owns the transient crafting grid and its UI mode. Inventory transfers are
// prepared against copies and committed only after both sides validate.
// A failed close leaves the session and its contents intact for recovery.
class CraftingSession final {
public:
    [[nodiscard]] CraftingMode mode() const noexcept { return mode_; }
    [[nodiscard]] bool is_open() const noexcept {
        return mode_ == CraftingMode::Player || mode_ == CraftingMode::Station ||
               mode_ == CraftingMode::Recovery;
    }
    [[nodiscard]] const CraftingGrid& grid() const noexcept { return grid_; }
    [[nodiscard]] CraftingSessionSnapshot snapshot() const noexcept;
    [[nodiscard]] bool restore(const CraftingSessionSnapshot& snapshot,
                               bool station_valid = false) noexcept;

    [[nodiscard]] bool open_player() noexcept;
    [[nodiscard]] bool open_station(bool station_valid) noexcept;
    [[nodiscard]] bool resume_recovery() noexcept;
    [[nodiscard]] bool suspend_recovery() noexcept;
    [[nodiscard]] SessionResult refresh_station(bool station_valid, Inventory& inventory) noexcept;
    [[nodiscard]] SessionResult move_inventory_to_grid(Inventory& inventory,
        std::size_t inventory_slot, std::size_t grid_slot, std::uint16_t count) noexcept;
    [[nodiscard]] SessionResult move_grid_to_inventory(Inventory& inventory,
        std::size_t grid_slot, std::uint16_t count) noexcept;
    [[nodiscard]] SessionResult craft(Inventory& inventory,
        CraftingMatch* crafted = nullptr) noexcept;
    [[nodiscard]] SessionResult close(Inventory& inventory) noexcept;

private:
    [[nodiscard]] SessionResult return_grid(Inventory& inventory) noexcept;
    CraftingMode mode_{CraftingMode::Closed};
    CraftingGrid grid_{CraftingGridSize::Player};
};

} // namespace mineshaft::game
