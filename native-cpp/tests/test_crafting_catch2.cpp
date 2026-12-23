#include "mineshaft/game/crafting.hpp"

#include <catch2/catch_test_macros.hpp>

using mineshaft::game::CraftingGrid;
using mineshaft::game::CraftingGridSize;
using mineshaft::game::CraftingMatch;
using mineshaft::game::CraftResult;
using mineshaft::game::Inventory;
using mineshaft::game::ItemId;
using mineshaft::game::ItemStack;
using mineshaft::game::RecipeBook;
using mineshaft::game::RecipeId;
using mineshaft::game::craft_one;

TEST_CASE("A log crafts four planks without changing the grid preview", "[crafting][recipe]") {
    CraftingGrid grid{};
    Inventory inventory{};
    REQUIRE(grid.set_slot(3U, ItemId::OakLog, 2U));
    CraftingMatch preview{};
    REQUIRE(RecipeBook::match(grid, preview));
    CHECK(preview.recipe == RecipeId::OakPlanks);
    CHECK((preview.output == ItemStack{ItemId::OakPlanks, 4U, 0U}));
    CHECK(grid.slots()[3].count == 2U);

    REQUIRE(craft_one(grid, inventory) == CraftResult::Crafted);
    CHECK(grid.slots()[3].count == 1U);
    CHECK(inventory.count(ItemId::OakPlanks) == 4U);
}

TEST_CASE("Player crafting supports sticks and a crafting table", "[crafting][recipe]") {
    CraftingGrid grid{};
    Inventory inventory{};
    REQUIRE(grid.set_slot(1U, ItemId::OakPlanks));
    REQUIRE(grid.set_slot(3U, ItemId::OakPlanks));
    REQUIRE(craft_one(grid, inventory) == CraftResult::Crafted);
    CHECK(inventory.count(ItemId::Stick) == 4U);
    CHECK(grid.slots()[1] == ItemStack{});
    CHECK(grid.slots()[3] == ItemStack{});

    REQUIRE(grid.set_slot(0U, ItemId::OakPlanks));
    REQUIRE(grid.set_slot(1U, ItemId::OakPlanks));
    REQUIRE(grid.set_slot(2U, ItemId::OakPlanks));
    REQUIRE(grid.set_slot(3U, ItemId::OakPlanks));
    CraftingMatch match{};
    REQUIRE(RecipeBook::match(grid, match));
    CHECK(match.recipe == RecipeId::CraftingTable);
    REQUIRE(craft_one(grid, inventory) == CraftResult::Crafted);
    CHECK(inventory.count(ItemId::CraftingTable) == 1U);
}

TEST_CASE("Three by three shaped recipes craft a durable pickaxe", "[crafting][tools]") {
    CraftingGrid player_grid{};
    REQUIRE(player_grid.set_slot(0U, ItemId::OakPlanks));
    REQUIRE(player_grid.set_slot(1U, ItemId::OakPlanks));
    REQUIRE(player_grid.set_slot(2U, ItemId::Stick));
    REQUIRE(player_grid.set_slot(3U, ItemId::Stick));
    CraftingMatch player_match{};
    CHECK_FALSE(RecipeBook::match(player_grid, player_match));

    CraftingGrid table_grid{CraftingGridSize::CraftingTable};
    REQUIRE(table_grid.set_slot(0U, ItemId::OakPlanks));
    REQUIRE(table_grid.set_slot(1U, ItemId::OakPlanks));
    REQUIRE(table_grid.set_slot(2U, ItemId::OakPlanks));
    REQUIRE(table_grid.set_slot(4U, ItemId::Stick));
    REQUIRE(table_grid.set_slot(7U, ItemId::Stick));
    CraftingMatch match{};
    REQUIRE(RecipeBook::match(table_grid, match));
    CHECK(match.recipe == RecipeId::WoodenPickaxe);
    CHECK(match.output.durability == Inventory::maximum_durability(ItemId::WoodenPickaxe));

    Inventory inventory{};
    REQUIRE(craft_one(table_grid, inventory) == CraftResult::Crafted);
    CHECK(inventory.count(ItemId::WoodenPickaxe) == 2U);
    CHECK(table_grid.slots()[0] == ItemStack{});
    CHECK(table_grid.slots()[7] == ItemStack{});
}

TEST_CASE("Stone pickaxe recipe consumes cobblestone and produces a durable tool", "[crafting][tools]") {
    CraftingGrid table_grid{CraftingGridSize::CraftingTable};
    REQUIRE(table_grid.set_slot(0U, ItemId::Cobblestone));
    REQUIRE(table_grid.set_slot(1U, ItemId::Cobblestone));
    REQUIRE(table_grid.set_slot(2U, ItemId::Cobblestone));
    REQUIRE(table_grid.set_slot(4U, ItemId::Stick));
    REQUIRE(table_grid.set_slot(7U, ItemId::Stick));

    Inventory inventory{};
    const auto before = inventory.count(ItemId::StonePickaxe);
    CraftingMatch preview{};
    REQUIRE(RecipeBook::match(table_grid, preview));
    CHECK(preview.recipe == RecipeId::StonePickaxe);
    CHECK((preview.output == ItemStack{ItemId::StonePickaxe, 1U,
                                      Inventory::maximum_durability(ItemId::StonePickaxe)}));
    REQUIRE(craft_one(table_grid, inventory) == CraftResult::Crafted);
    CHECK(inventory.count(ItemId::StonePickaxe) == before + 1U);
    CHECK(table_grid.slots()[0] == ItemStack{});
    CHECK(table_grid.slots()[7] == ItemStack{});
}

TEST_CASE("Crafting rejects extra ingredients and unavailable outputs atomically", "[crafting][transaction]") {
    CraftingGrid grid{};
    REQUIRE(grid.set_slot(0U, ItemId::OakLog));
    REQUIRE(grid.set_slot(1U, ItemId::Dirt));
    CraftingMatch match{};
    CHECK_FALSE(RecipeBook::match(grid, match));

    REQUIRE(grid.clear_slot(1U));
    Inventory full{};
    Inventory::SlotArray full_slots{};
    for (auto& slot : full_slots) slot = ItemStack{ItemId::Dirt, 64U, 0U};
    REQUIRE(full.restore(full_slots, 0U));
    const auto before = grid.slots();
    CHECK(craft_one(grid, full) == CraftResult::InventoryFull);
    CHECK(grid.slots() == before);
    CHECK(full.count(ItemId::OakPlanks) == 0U);
}

TEST_CASE("Crafting grid restore and consumption are bounds checked", "[crafting][safety]") {
    CraftingGrid grid{};
    auto invalid = grid.slots();
    invalid[8] = ItemStack{ItemId::OakLog, 1U, 0U};
    CHECK_FALSE(grid.restore(invalid));
    CHECK(grid.slots() == CraftingGrid::SlotArray{});
    CHECK_FALSE(grid.set_slot(4U, ItemId::OakLog));
    CHECK_FALSE(grid.set_slot(0U, ItemId::WoodenPickaxe));
    CHECK_FALSE(grid.consume({1U, 0U, 0U, 0U, 1U, 0U, 0U, 0U, 0U}));
    CHECK(grid.slots() == CraftingGrid::SlotArray{});
}

TEST_CASE("Crafting session transfers, previews, crafts, and closes without item loss", "[crafting][session]") {
    using mineshaft::game::CraftingMode;
    using mineshaft::game::CraftingSession;
    using mineshaft::game::SessionResult;

    Inventory inventory{};
    REQUIRE(inventory.add(ItemId::OakLog, 2U));
    CraftingSession session{};
    CHECK(session.mode() == CraftingMode::Closed);
    REQUIRE(session.open_player());
    REQUIRE(session.move_inventory_to_grid(inventory, 7U, 0U, 2U) == SessionResult::Ok);
    CHECK(inventory.count(ItemId::OakLog) == 0U);
    CraftingMatch preview{};
    REQUIRE(RecipeBook::match(session.grid(), preview));
    CHECK(preview.recipe == RecipeId::OakPlanks);
    REQUIRE(session.craft(inventory) == SessionResult::Ok);
    CHECK(inventory.count(ItemId::OakPlanks) == 4U);
    REQUIRE(session.close(inventory) == SessionResult::Ok);
    CHECK(session.mode() == CraftingMode::Closed);
}

TEST_CASE("A stale crafting station returns ingredients or enters safe recovery", "[crafting][session]") {
    using mineshaft::game::CraftingMode;
    using mineshaft::game::CraftingSession;
    using mineshaft::game::SessionResult;

    Inventory inventory{};
    REQUIRE(inventory.add(ItemId::OakPlanks, 3U));
    CraftingSession session{};
    CHECK_FALSE(session.open_station(false));
    REQUIRE(session.open_station(true));
    REQUIRE(session.move_inventory_to_grid(inventory, 7U, 0U, 2U) == SessionResult::Ok);
    CHECK(session.refresh_station(false, inventory) == SessionResult::StaleStation);
    CHECK(session.mode() == CraftingMode::Player);
    CHECK(session.grid().dimension() == 2U);
    CHECK(inventory.count(ItemId::OakPlanks) == 3U);

    Inventory full{};
    Inventory::SlotArray slots{};
    slots.fill(ItemStack{ItemId::OakPlanks, 64U, 0U});
    slots[7U] = ItemStack{ItemId::Stick, 2U, 0U};
    REQUIRE(full.restore(slots, 0U));
    CraftingSession recovery{};
    REQUIRE(recovery.open_station(true));
    REQUIRE(recovery.move_inventory_to_grid(full, 7U, 0U, 2U) == SessionResult::Ok);
    REQUIRE(full.add(ItemId::OakPlanks, 64U));
    CHECK(recovery.refresh_station(false, full) == SessionResult::InventoryFull);
    CHECK(recovery.mode() == CraftingMode::Recovery);
    CHECK((recovery.grid().slots()[0] == ItemStack{ItemId::Stick, 2U, 0U}));
    CHECK(recovery.craft(full) == SessionResult::StaleStation);
    REQUIRE(recovery.suspend_recovery());
    CHECK(recovery.mode() == CraftingMode::Stashed);
    CHECK_FALSE(recovery.is_open());
    REQUIRE(recovery.resume_recovery());
    CHECK(recovery.is_open());
}

TEST_CASE("Crafting session snapshots preserve recovery grids and reject corrupt data", "[crafting][persistence]") {
    using mineshaft::game::CraftingMode;
    using mineshaft::game::CraftingSession;
    using mineshaft::game::CraftingSessionSnapshot;

    CraftingSession session{};
    REQUIRE(session.open_station(true));
    CraftingSessionSnapshot state = session.snapshot();
    state.mode = CraftingMode::Recovery;
    state.slots[8] = ItemStack{ItemId::Stick, 3U, 0U};
    REQUIRE(session.restore(state));
    CHECK(session.mode() == CraftingMode::Recovery);
    CHECK((session.grid().slots()[8] == ItemStack{ItemId::Stick, 3U, 0U}));

    auto invalid = state;
    invalid.dimension = 2U;
    CraftingSession restored{};
    CHECK_FALSE(restored.restore(invalid));
    invalid = state;
    invalid.slots[8] = ItemStack{ItemId::WoodenPickaxe, 1U,
        Inventory::maximum_durability(ItemId::WoodenPickaxe)};
    CHECK_FALSE(restored.restore(invalid));
}
