#include "mineshaft/game/inventory.hpp"
#include "mineshaft/game/mining.hpp"

#include <catch2/catch_test_macros.hpp>

using mineshaft::BlockStateId;
using mineshaft::game::BlockDrop;
using mineshaft::game::Inventory;
using mineshaft::game::ItemId;
using mineshaft::game::ItemStack;
using mineshaft::game::MiningToolTier;

TEST_CASE("Sandbox inventory loadout is deterministic", "[inventory][hotbar]") {
    Inventory inventory{};
    REQUIRE(inventory.slots().size() == Inventory::kSlotCount);
    CHECK(inventory.selected_slot() == 1U);
    CHECK((inventory.selected_stack() == ItemStack{ItemId::Dirt, 64U}));
    CHECK(inventory.count(ItemId::Stone) == 32U);
    CHECK(inventory.count(ItemId::Dirt) == 64U);
}

TEST_CASE("Inventory additions are atomic and merge compatible stacks", "[inventory]") {
    Inventory inventory{};
    REQUIRE(inventory.add(ItemId::Stone, 40U));
    CHECK(inventory.count(ItemId::Stone) == 72U);
    REQUIRE(inventory.remove(ItemId::Stone, 65U));
    CHECK(inventory.count(ItemId::Stone) == 7U);

    const auto before = inventory.slots();
    CHECK_FALSE(inventory.add(ItemId::Dirt, 500U));
    CHECK(inventory.slots() == before);
    CHECK_FALSE(inventory.add(ItemId::None, 1U));
    CHECK_FALSE(inventory.add(ItemId::Stone, 0U));
}

TEST_CASE("Inventory selection and consumption obey bounds", "[inventory][hotbar]") {
    Inventory inventory{};
    REQUIRE(inventory.select(8U));
    CHECK(inventory.selected_slot() == 8U);
    CHECK_FALSE(inventory.select(Inventory::kSlotCount));
    CHECK_FALSE(inventory.consume_selected());
    REQUIRE(inventory.select(1U));
    REQUIRE(inventory.consume_selected());
    CHECK((inventory.selected_stack() == ItemStack{ItemId::Dirt, 63U}));
}

TEST_CASE("Inventory restore validates the full snapshot before committing", "[inventory][persistence]") {
    Inventory inventory{};
    REQUIRE(inventory.select(3U));
    const auto before = inventory.slots();
    auto invalid = before;
    invalid[0] = ItemStack{ItemId::Stone, 65U};
    CHECK_FALSE(inventory.restore(invalid, 2U));
    CHECK(inventory.slots() == before);
    CHECK(inventory.selected_slot() == 3U);

    REQUIRE(inventory.restore(before, 2U));
    CHECK(inventory.slots() == before);
    CHECK(inventory.selected_slot() == 2U);
}

TEST_CASE("Solid block and item identifiers remain explicitly mapped", "[inventory][registry]") {
    BlockStateId block = 0U;
    ItemId item = ItemId::None;
    REQUIRE(Inventory::to_block(ItemId::Sandstone, block));
    CHECK(block == 6U);
    REQUIRE(Inventory::from_block(block, item));
    CHECK(item == ItemId::Sandstone);
    CHECK_FALSE(Inventory::from_block(0U, item));
    CHECK_FALSE(Inventory::from_block(7U, item));
    CHECK_FALSE(Inventory::to_block(ItemId::None, block));
}

TEST_CASE("Survival block drops differ from placed block states") {
    BlockDrop drop{};
    REQUIRE(Inventory::drop_for_block(1U, true, drop));
    CHECK((drop == BlockDrop{ItemId::Cobblestone, 1U}));
    REQUIRE(Inventory::drop_for_block(3U, true, drop));
    CHECK((drop == BlockDrop{ItemId::Dirt, 1U}));
    REQUIRE(Inventory::drop_for_block(5U, true, drop));
    CHECK((drop == BlockDrop{ItemId::Snowball, 4U}));
    CHECK_FALSE(Inventory::drop_for_block(1U, false, drop));
    CHECK((drop == BlockDrop{}));
    CHECK_FALSE(Inventory::drop_for_block(7U, true, drop));
    BlockStateId state = 99U;
    CHECK_FALSE(Inventory::to_block(ItemId::Cobblestone, state));
    CHECK_FALSE(Inventory::to_block(ItemId::Snowball, state));
}

TEST_CASE("Pickaxes are non-stackable and have stable mining profiles", "[inventory][tools][mining]") {
    Inventory inventory{};
    CHECK((inventory.slots()[6] == ItemStack{ItemId::WoodenPickaxe, 1U, 59U}));
    CHECK(Inventory::maximum_stack_size(ItemId::WoodenPickaxe) == 1U);
    CHECK(Inventory::maximum_stack_size(ItemId::DiamondPickaxe) == 1U);
    CHECK(Inventory::maximum_stack_size(ItemId::Snowball) == Inventory::kMaximumStack);
    REQUIRE(inventory.add(ItemId::WoodenPickaxe, 2U));
    CHECK(inventory.count(ItemId::WoodenPickaxe) == 3U);

    auto corrupt = inventory.slots();
    corrupt[6].count = 2U;
    Inventory restored{};
    CHECK_FALSE(restored.restore(corrupt, 1U));

    CHECK(mineshaft::game::mining_tool_for_item(ItemId::WoodenPickaxe).tier == MiningToolTier::Wood);
    CHECK(mineshaft::game::mining_tool_for_item(ItemId::WoodenPickaxe).speed == 2.0F);
    CHECK(mineshaft::game::mining_tool_for_item(ItemId::StonePickaxe).speed == 4.0F);
    CHECK(mineshaft::game::mining_tool_for_item(ItemId::IronPickaxe).speed == 6.0F);
    CHECK(mineshaft::game::mining_tool_for_item(ItemId::DiamondPickaxe).speed == 8.0F);
    CHECK(mineshaft::game::mining_tool_for_item(ItemId::Dirt).tier == MiningToolTier::Hand);
}

TEST_CASE("Pickaxe durability is applied, persisted and migrated safely", "[inventory][tools][durability][persistence]") {
    Inventory inventory{};
    REQUIRE(inventory.select(6U));
    CHECK(Inventory::maximum_durability(ItemId::WoodenPickaxe) == 59U);
    CHECK(Inventory::maximum_durability(ItemId::GoldPickaxe) == 32U);
    CHECK(Inventory::maximum_durability(ItemId::StonePickaxe) == 131U);
    CHECK(Inventory::maximum_durability(ItemId::CopperPickaxe) == 190U);
    CHECK(Inventory::maximum_durability(ItemId::IronPickaxe) == 250U);
    CHECK(Inventory::maximum_durability(ItemId::DiamondPickaxe) == 1561U);
    CHECK(Inventory::maximum_durability(ItemId::NetheritePickaxe) == 2031U);
    CHECK(inventory.damage_selected_tool() == mineshaft::game::ToolDamageResult::Damaged);
    CHECK(inventory.selected_stack().durability == 58U);

    Inventory restored{};
    REQUIRE(restored.restore(inventory.slots(), inventory.selected_slot()));
    CHECK(restored.selected_stack().durability == 58U);
    CHECK(restored.damage_selected_tool(58U) == mineshaft::game::ToolDamageResult::Broken);
    CHECK((restored.selected_stack() == ItemStack{}));

    auto legacy_slots = inventory.slots();
    legacy_slots[6].durability = 0U;
    REQUIRE(restored.restore_legacy(legacy_slots, 6U));
    CHECK(restored.selected_stack().durability == Inventory::maximum_durability(ItemId::WoodenPickaxe));

    auto corrupt = restored.slots();
    corrupt[6].durability = 0U;
    CHECK_FALSE(restored.restore(corrupt, 6U));
    CHECK(restored.selected_stack().durability == Inventory::maximum_durability(ItemId::WoodenPickaxe));

    corrupt = restored.slots();
    corrupt[6].durability = static_cast<std::uint16_t>(Inventory::maximum_durability(ItemId::WoodenPickaxe) + 1U);
    CHECK_FALSE(restored.restore(corrupt, 6U));
}

TEST_CASE("Gold, copper and netherite pickaxes retain stable material profiles", "[inventory][tools][compatibility]") {
    CHECK(Inventory::maximum_stack_size(ItemId::GoldPickaxe) == 1U);
    CHECK(Inventory::maximum_stack_size(ItemId::CopperPickaxe) == 1U);
    CHECK(Inventory::maximum_stack_size(ItemId::NetheritePickaxe) == 1U);
    CHECK(mineshaft::game::mining_tool_for_item(ItemId::GoldPickaxe).speed == 12.0F);
    CHECK(mineshaft::game::mining_tool_for_item(ItemId::CopperPickaxe).speed == 5.0F);
    CHECK(mineshaft::game::mining_tool_for_item(ItemId::NetheritePickaxe).speed == 9.0F);
}
