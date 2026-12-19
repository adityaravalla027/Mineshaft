/**
 * Durability rules for MAATI's current wooden/stone tool and weapon set.
 * Values are original game data, not a promise of exact Minecraft parity.
 */
export const ITEM_DURABILITY = Object.freeze({
  WOODEN_PICKAXE: 59,
  WOODEN_AXE: 59,
  WOODEN_SHOVEL: 59,
  WOODEN_HOE: 59,
  WOODEN_SWORD: 59,
  STONE_PICKAXE: 131,
  STONE_AXE: 131,
  STONE_SHOVEL: 131,
  STONE_HOE: 131,
  STONE_SWORD: 131,
  IRON_PICKAXE: 250,
  IRON_AXE: 250,
  IRON_SHOVEL: 250,
  IRON_HOE: 250,
  IRON_SWORD: 250,
});

export function getMaxDurability(itemKey) {
  return ITEM_DURABILITY[itemKey] ?? 0;
}

export function normalizeDurability(item) {
  if (!item || typeof item !== 'object') return item;
  const defaultMaximum = getMaxDurability(item.key);
  if (!defaultMaximum) {
    delete item.durability;
    delete item.maxDurability;
    return item;
  }

  const maximum = Number.isSafeInteger(item.maxDurability) && item.maxDurability > 0
    ? Math.min(item.maxDurability, defaultMaximum)
    : defaultMaximum;
  const value = item.broken === true
    ? 0
    : Number.isSafeInteger(item.durability)
      ? Math.max(0, Math.min(maximum, item.durability))
      : maximum;

  item.maxDurability = maximum;
  item.durability = value;
  item.broken = item.broken === true || (item.count > 0 && item.durability === 0);
  if (item.broken) item.count = 0;
  return item;
}

export function applyDurabilityDamage(item, amount = 1) {
  if (!item || getMaxDurability(item.key) === 0 || !Number.isSafeInteger(amount) || amount <= 0) {
    return Object.freeze({ damaged: false, broken: false, durability: item?.durability ?? null, maxDurability: item?.maxDurability ?? null });
  }
  normalizeDurability(item);
  if (item.count <= 0 || item.durability <= 0) {
    return Object.freeze({ damaged: false, broken: false, durability: item.durability, maxDurability: item.maxDurability });
  }

  item.durability = Math.max(0, item.durability - amount);
  const broken = item.durability === 0;
  item.broken = broken;
  if (broken) item.count = 0;
  return Object.freeze({ damaged: true, broken, durability: item.durability, maxDurability: item.maxDurability });
}