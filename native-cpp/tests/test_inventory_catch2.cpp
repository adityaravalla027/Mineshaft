#include "mineshaft/game/inventory.hpp"

#include <catch2/catch_test_macros.hpp>

using mineshaft::BlockStateId;
using mineshaft::game::Inventory;
using mineshaft::game::ItemId;
using mineshaft::game::ItemStack;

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
