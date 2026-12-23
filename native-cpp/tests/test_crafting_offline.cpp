#include "mineshaft/game/crafting.hpp"

#include <cstdlib>
#include <iostream>

int main() {
    using namespace mineshaft::game;
    std::size_t checks = 0U;
    std::size_t failures = 0U;
    const auto check = [&](bool condition, const char* label) {
        ++checks;
        if (!condition) {
            ++failures;
            std::cerr << "FAIL: " << label << '\n';
        }
    };

    CraftingGrid player{};
    Inventory inventory{};
    check(player.set_slot(3U, ItemId::OakLog, 2U), "place oak logs in player grid");
    CraftingMatch preview{};
    check(RecipeBook::match(player, preview), "preview log to planks");
    check(preview.recipe == RecipeId::OakPlanks, "recipe id is planks");
    check(preview.output == ItemStack{ItemId::OakPlanks, 4U, 0U}, "planks output count");
    check(craft_one(player, inventory) == CraftResult::Crafted, "craft planks");
    check(player.slots()[3].count == 1U, "consume one log");
    check(inventory.count(ItemId::OakPlanks) == 4U, "planks enter inventory");

    check(player.clear(), "clear crafting grid");
    check(player.set_slot(1U, ItemId::OakPlanks), "place first plank");
    check(player.set_slot(3U, ItemId::OakPlanks), "place second plank");
    check(craft_one(player, inventory) == CraftResult::Crafted, "craft sticks");
    check(inventory.count(ItemId::Stick) == 4U, "four sticks output");

    check(inventory.remove(ItemId::Sand, 32U), "free one inventory slot for crafting output");
    check(inventory.remove(ItemId::Snow, 32U), "free second inventory slot for crafting output");
    check(player.clear(), "clear crafting grid");
    check(player.set_slot(0U, ItemId::OakPlanks), "table plank 0");
    check(player.set_slot(1U, ItemId::OakPlanks), "table plank 1");
    check(player.set_slot(2U, ItemId::OakPlanks), "table plank 2");
    check(player.set_slot(3U, ItemId::OakPlanks), "table plank 3");
    check(craft_one(player, inventory) == CraftResult::Crafted, "craft crafting table");
    check(inventory.count(ItemId::CraftingTable) == 1U, "crafting table output");
    check(inventory.remove(ItemId::CraftingTable), "free crafting table slot for next tool");

    CraftingGrid table{CraftingGridSize::CraftingTable};
    check(table.set_slot(0U, ItemId::OakPlanks), "pickaxe plank 0");
    check(table.set_slot(1U, ItemId::OakPlanks), "pickaxe plank 1");
    check(table.set_slot(2U, ItemId::OakPlanks), "pickaxe plank 2");
    check(table.set_slot(4U, ItemId::Stick), "pickaxe stick 0");
    check(table.set_slot(7U, ItemId::Stick), "pickaxe stick 1");
    check(RecipeBook::match(table, preview), "preview wooden pickaxe");
    check(preview.recipe == RecipeId::WoodenPickaxe, "wooden pickaxe recipe");
    check(craft_one(table, inventory) == CraftResult::Crafted, "craft wooden pickaxe");
    check(inventory.count(ItemId::WoodenPickaxe) == 2U, "wooden pickaxe added to inventory");

    CraftingGrid stone_table{CraftingGridSize::CraftingTable};
    check(stone_table.set_slot(0U, ItemId::Cobblestone), "stone pickaxe cobblestone 0");
    check(stone_table.set_slot(1U, ItemId::Cobblestone), "stone pickaxe cobblestone 1");
    check(stone_table.set_slot(2U, ItemId::Cobblestone), "stone pickaxe cobblestone 2");
    check(stone_table.set_slot(4U, ItemId::Stick), "stone pickaxe stick 0");
    check(stone_table.set_slot(7U, ItemId::Stick), "stone pickaxe stick 1");
    const auto stone_pickaxes_before = inventory.count(ItemId::StonePickaxe);
    check(RecipeBook::match(stone_table, preview), "preview stone pickaxe");
    check(preview.recipe == RecipeId::StonePickaxe, "stone pickaxe recipe");
    check(preview.output.durability == Inventory::maximum_durability(ItemId::StonePickaxe),
          "stone pickaxe receives full durability");
    check(craft_one(stone_table, inventory) == CraftResult::Crafted, "craft stone pickaxe");
    check(inventory.count(ItemId::StonePickaxe) == stone_pickaxes_before + 1U,
          "stone pickaxe added as a new tool");
    check(stone_table.slots()[0] == ItemStack{}, "stone recipe consumes first cobblestone");
    check(stone_table.slots()[7] == ItemStack{}, "stone recipe consumes second stick");

    // Player crafting session: inventory-to-grid transfer, preview, craft, close.
    Inventory session_inventory{};
    check(session_inventory.add(ItemId::OakLog, 2U), "seed session with oak logs");
    CraftingSession session{};
    check(session.mode() == CraftingMode::Closed, "session starts closed");
    check(session.open_player(), "open player crafting");
    check(session.mode() == CraftingMode::Player, "player mode entered");
    check(session.move_inventory_to_grid(session_inventory, 7U, 0U, 2U) == SessionResult::Ok,
          "move logs from inventory to player grid");
    check(session_inventory.count(ItemId::OakLog) == 0U, "transfer removes logs from inventory");
    check(session.grid().slots()[0] == ItemStack{ItemId::OakLog, 2U, 0U},
          "transfer puts logs in grid");
    check(session.craft(session_inventory) == SessionResult::Ok, "session crafts previewed recipe");
    check(session_inventory.count(ItemId::OakPlanks) == 4U, "session output enters inventory");
    check(session.close(session_inventory) == SessionResult::Ok, "close empty player session");
    check(session.mode() == CraftingMode::Closed, "session returns to closed state");

    // Station sessions require a valid station and fall back safely when stale.
    check(!session.open_station(false), "cannot open invalid crafting station");
    check(session.open_station(true), "open valid crafting station");
    check(session.grid().dimension() == 3U, "station exposes three by three grid");
    check(session.move_inventory_to_grid(session_inventory, 7U, 0U, 1U) == SessionResult::Ok,
          "move plank into station grid");
    check(session.refresh_station(false, session_inventory) == SessionResult::StaleStation,
          "stale station closes station mode");
    check(session.mode() == CraftingMode::Player, "stale station returns to player mode");
    check(session.grid().dimension() == 2U, "stale station resets to player grid");
    check(session_inventory.count(ItemId::OakPlanks) == 4U,
          "station ingredients return to inventory without loss");

    // A full inventory must never make close discard grid contents.
    Inventory full_inventory{};
    Inventory::SlotArray full_slots{};
    full_slots.fill(ItemStack{ItemId::OakPlanks, 64U, 0U});
    full_slots[7U] = ItemStack{ItemId::Stick, 2U, 0U};
    check(full_inventory.restore(full_slots, 0U), "prepare inventory with one stick slot");
    CraftingSession recovery{};
    check(recovery.open_station(true), "open station for recovery test");
    check(recovery.move_inventory_to_grid(full_inventory, 7U, 0U, 2U) == SessionResult::Ok,
          "move sticks into station grid before filling inventory");
    check(full_inventory.add(ItemId::OakPlanks, 64U), "fill the freed inventory slot");
    check(recovery.close(full_inventory) == SessionResult::InventoryFull,
          "full inventory blocks close");
    check(recovery.is_open(), "blocked close preserves open recovery session");
    check(recovery.grid().slots()[0] == ItemStack{ItemId::Stick, 2U, 0U},
          "blocked close preserves grid contents");
    check(recovery.refresh_station(false, full_inventory) == SessionResult::InventoryFull,
          "stale station enters recovery when return is blocked");
    check(recovery.mode() == CraftingMode::Recovery, "station mode is no longer active");
    check(recovery.craft(full_inventory) == SessionResult::StaleStation,
          "recovery grid cannot craft without station");
    const auto recovery_snapshot = recovery.snapshot();
    CraftingSession restored_recovery{};
    check(restored_recovery.restore(recovery_snapshot), "restore crafting recovery snapshot");
    check(restored_recovery.mode() == CraftingMode::Recovery,
          "restored stale station remains in recovery mode");
    check(restored_recovery.grid().slots()[0] == ItemStack{ItemId::Stick, 2U, 0U},
          "restored recovery snapshot preserves ingredients");
    check(restored_recovery.suspend_recovery(), "suspend recovery UI without discarding grid");
    check(!restored_recovery.is_open(), "stashed recovery lets the player return to the world");
    check(restored_recovery.mode() == CraftingMode::Stashed, "stashed mode retains recovery contents");
    CraftingSession restored_stashed{};
    check(restored_stashed.restore(restored_recovery.snapshot()), "restore stashed recovery snapshot");
    check(restored_stashed.mode() == CraftingMode::Stashed && !restored_stashed.is_open(),
          "stashed recovery survives save and remains hidden");
    check(restored_stashed.resume_recovery(), "reopen stashed recovery grid after restore");
    check(restored_stashed.is_open(), "resumed recovery UI is visible");
    auto corrupt_session = recovery_snapshot;
    corrupt_session.dimension = 1U;
    check(!restored_recovery.restore(corrupt_session), "reject invalid crafting session dimensions");

    const auto final = inventory.slots();
    check(inventory.restore(final, inventory.selected_slot()), "inventory output remains restorable");
    std::cout << "Mineshaft crafting offline checks: " << checks - failures << '/' << checks << " passed\n";
    return failures == 0U ? EXIT_SUCCESS : EXIT_FAILURE;
}
