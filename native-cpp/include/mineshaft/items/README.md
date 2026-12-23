# Items module contract

`ItemStack` is 16 bytes: item ID uint32, count uint16, durability uint16, component blob offset uint32, blob length uint16 and flags uint16. Component payloads are versioned and canonical. Inventory mutations are server commands with expected revision, validate-all-then-commit semantics. Recipes support 2×2 and 3×3 shaped, mirrored-shaped and shapeless matching; furnace and brewing work are tick-counted.
