/**
 * Deterministic block-mining profiles for the MAATI survival simulation.
 *
 * This models the familiar Minecraft-style distinction between a preferred
 * tool, a minimum harvest tier and raw hand-breaking speed. It is an
 * independent implementation, not a copied Mojang implementation.
 */

import { BLOCKS, CONFIG } from '../core/config.js';

const TOOL_PROFILES = Object.freeze({
  WOODEN_PICKAXE: Object.freeze({ type: 'pickaxe', tier: 1, speed: 2 }),
  STONE_PICKAXE: Object.freeze({ type: 'pickaxe', tier: 2, speed: 4 }),
  WOODEN_AXE: Object.freeze({ type: 'axe', tier: 1, speed: 2 }),
  STONE_AXE: Object.freeze({ type: 'axe', tier: 2, speed: 4 }),
  WOODEN_SHOVEL: Object.freeze({ type: 'shovel', tier: 1, speed: 2 }),
  STONE_SHOVEL: Object.freeze({ type: 'shovel', tier: 2, speed: 4 }),
  WOODEN_HOE: Object.freeze({ type: 'hoe', tier: 1, speed: 2 }),
  STONE_HOE: Object.freeze({ type: 'hoe', tier: 2, speed: 4 }),
  IRON_PICKAXE: Object.freeze({ type: 'pickaxe', tier: 3, speed: 6 }),
  IRON_AXE: Object.freeze({ type: 'axe', tier: 3, speed: 6 }),
  IRON_SHOVEL: Object.freeze({ type: 'shovel', tier: 3, speed: 6 }),
  IRON_HOE: Object.freeze({ type: 'hoe', tier: 3, speed: 6 }),
});

const BLOCK_MINING_RULES = Object.freeze({
  [BLOCKS.STONE.id]: Object.freeze({ preferredTool: 'pickaxe', requiredTier: 1 }),
  [BLOCKS.COBBLESTONE.id]: Object.freeze({ preferredTool: 'pickaxe', requiredTier: 1 }),
  [BLOCKS.COAL_ORE.id]: Object.freeze({ preferredTool: 'pickaxe', requiredTier: 1 }),
  [BLOCKS.IRON_ORE.id]: Object.freeze({ preferredTool: 'pickaxe', requiredTier: 2 }),
  [BLOCKS.FURNACE.id]: Object.freeze({ preferredTool: 'pickaxe', requiredTier: 1 }),
  [BLOCKS.SANDSTONE.id]: Object.freeze({ preferredTool: 'pickaxe', requiredTier: 1 }),
  [BLOCKS.SAND.id]: Object.freeze({ preferredTool: 'shovel', requiredTier: 0 }),
  [BLOCKS.DIRT.id]: Object.freeze({ preferredTool: 'shovel', requiredTier: 0 }),
  [BLOCKS.GRASS.id]: Object.freeze({ preferredTool: 'shovel', requiredTier: 0 }),
  [BLOCKS.CLAY.id]: Object.freeze({ preferredTool: 'shovel', requiredTier: 0 }),
  [BLOCKS.FARMLAND.id]: Object.freeze({ preferredTool: 'shovel', requiredTier: 0 }),
  [BLOCKS.WHEAT_CROP.id]: Object.freeze({ preferredTool: 'hoe', requiredTier: 0 }),
  [BLOCKS.WHEAT_CROP_1.id]: Object.freeze({ preferredTool: 'hoe', requiredTier: 0 }),
  [BLOCKS.WHEAT_CROP_2.id]: Object.freeze({ preferredTool: 'hoe', requiredTier: 0 }),
  [BLOCKS.WHEAT_CROP_3.id]: Object.freeze({ preferredTool: 'hoe', requiredTier: 0 }),
  [BLOCKS.WHEAT_CROP_4.id]: Object.freeze({ preferredTool: 'hoe', requiredTier: 0 }),
  [BLOCKS.SNOW.id]: Object.freeze({ preferredTool: 'shovel', requiredTier: 0 }),
  [BLOCKS.MUD.id]: Object.freeze({ preferredTool: 'shovel', requiredTier: 0 }),
  [BLOCKS.LEAVES.id]: Object.freeze({ preferredTool: 'hoe', requiredTier: 0 }),
  [BLOCKS.HAY.id]: Object.freeze({ preferredTool: 'hoe', requiredTier: 0 }),
  [BLOCKS.WOOD.id]: Object.freeze({ preferredTool: 'axe', requiredTier: 0 }),
  [BLOCKS.PLANKS.id]: Object.freeze({ preferredTool: 'axe', requiredTier: 0 }),
  [BLOCKS.CRAFTING_TABLE.id]: Object.freeze({ preferredTool: 'axe', requiredTier: 0 }),
});

const DEFAULT_HAND_SPEED = 1;
const HARVEST_BREAK_FACTOR_SECONDS = 1.5;
const NON_HARVEST_BREAK_FACTOR_SECONDS = 5;
const TICK_RATE = CONFIG.SIMULATION_TICK_RATE;

/**
 * Return a fully-derived mining profile for the block currently targeted.
 * `heldItemKey` is the selected hotbar item, not any item in the backpack.
 */
export function getMiningProfile(block, heldItemKey = null) {
  if (!block || !Number.isFinite(block.hardness) || block.hardness < 0 || !block.drops) {
    return Object.freeze({
      canBreak: false,
      canHarvest: false,
      correctTool: false,
      toolType: null,
      toolTier: 0,
      speed: 0,
      breakSeconds: Infinity,
      breakTicks: Infinity,
      damagePerTick: 0,
      requiredTool: null,
      requiredTier: 0,
    });
  }

  const rule = BLOCK_MINING_RULES[block.id] || null;
  const tool = TOOL_PROFILES[heldItemKey] || null;
  const toolMatches = !!rule?.preferredTool && tool?.type === rule.preferredTool;
  const tierSatisfied = !rule || rule.requiredTier === 0 || (toolMatches && tool.tier >= rule.requiredTier);
  const canHarvest = tierSatisfied;
  const correctTool = toolMatches && (rule.requiredTier === 0 || tool.tier >= rule.requiredTier);
  const speed = toolMatches ? tool.speed : DEFAULT_HAND_SPEED;
  const breakFactor = canHarvest ? HARVEST_BREAK_FACTOR_SECONDS : NON_HARVEST_BREAK_FACTOR_SECONDS;
  // Java-style mining damage is accumulated in 20 Hz ticks. Ceil here rather
  // than allowing a continuous seconds accumulator to break between ticks.
  const damagePerTick = block.hardness === 0
    ? Infinity
    : speed / (block.hardness * breakFactor * TICK_RATE);
  const breakTicks = block.hardness === 0
    ? 0
    : Math.ceil(1 / damagePerTick - 1e-12);
  const breakSeconds = breakTicks / TICK_RATE;

  return Object.freeze({
    canBreak: true,
    canHarvest,
    correctTool,
    toolType: tool?.type || null,
    toolTier: tool?.tier || 0,
    speed,
    breakSeconds,
    breakTicks,
    damagePerTick,
    requiredTool: rule?.preferredTool || null,
    requiredTier: rule?.requiredTier || 0,
  });
}


/**
 * Add one simulation tick of mining damage while preserving work across a
 * held-tool change. The block target owns the work accumulator; tool changes
 * only change the damage delivered by subsequent ticks.
 */
export function advanceMiningWork(currentWork, profile) {
  if (!Number.isFinite(currentWork) || currentWork < 0) {
    throw new TypeError('Mining work must be a finite non-negative number');
  }
  if (!profile || !Number.isFinite(profile.breakTicks) || profile.breakTicks < 0) {
    return Math.min(1, currentWork);
  }
  if (profile.breakTicks === 0) return 1;
  if (!Number.isFinite(profile.damagePerTick) || profile.damagePerTick < 0) {
    return Math.min(1, currentWork);
  }
  const next = currentWork + profile.damagePerTick;
  return next >= 1 - 1e-9 ? 1 : Math.min(1, next);
}

export function getSelectedWeaponDamage(heldItemKey = null) {
  if (heldItemKey === 'IRON_SWORD') return 10;
  if (heldItemKey === 'STONE_SWORD') return 8;
  if (heldItemKey === 'WOODEN_SWORD') return 5;
  return 2;
}

export const MINING_RULES = Object.freeze({
  tools: TOOL_PROFILES,
  blocks: BLOCK_MINING_RULES,
  harvestBreakFactorSeconds: HARVEST_BREAK_FACTOR_SECONDS,
  nonHarvestBreakFactorSeconds: NON_HARVEST_BREAK_FACTOR_SECONDS,
  tickRate: TICK_RATE,
});