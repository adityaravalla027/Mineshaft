import test from 'node:test';
import assert from 'node:assert/strict';
import { BLOCKS } from '../src/core/config.js';
import { advanceMiningWork, getMiningProfile, getSelectedWeaponDamage } from '../src/systems/mining.js';

test('stone requires a pickaxe of at least wooden tier to harvest', () => {
  assert.equal(getMiningProfile(BLOCKS.STONE, null).canHarvest, false);
  assert.equal(getMiningProfile(BLOCKS.STONE, 'WOODEN_PICKAXE').canHarvest, true);
  assert.equal(getMiningProfile(BLOCKS.STONE, 'STONE_PICKAXE').canHarvest, true);
});

test('iron ore requires stone-tier pickaxe, not a wooden pickaxe', () => {
  assert.equal(getMiningProfile(BLOCKS.IRON_ORE, 'WOODEN_PICKAXE').canHarvest, false);
  assert.equal(getMiningProfile(BLOCKS.IRON_ORE, 'STONE_PICKAXE').canHarvest, true);
  const woodProfile = getMiningProfile(BLOCKS.IRON_ORE, 'WOODEN_PICKAXE');
  assert.equal(woodProfile.breakTicks, 150);
  assert.ok(Math.abs(woodProfile.damagePerTick - (2 / (3 * 100))) < 1e-12);
  assert.equal(getMiningProfile(BLOCKS.IRON_ORE, null).breakSeconds, BLOCKS.IRON_ORE.hardness * 5);
});

test('backpack possession does not affect mining profile without selected tool', () => {
  const bareHand = getMiningProfile(BLOCKS.STONE, null);
  assert.equal(bareHand.speed, 1);
  assert.equal(bareHand.canHarvest, false);
  assert.equal(bareHand.breakSeconds, BLOCKS.STONE.hardness * 5);
});

test('only the selected matching tool contributes its speed', () => {
  const woodPick = getMiningProfile(BLOCKS.STONE, 'WOODEN_PICKAXE');
  const stonePick = getMiningProfile(BLOCKS.STONE, 'STONE_PICKAXE');
  const wrongTool = getMiningProfile(BLOCKS.STONE, 'WOODEN_AXE');
  assert.equal(woodPick.speed, 2);
  assert.equal(stonePick.speed, 4);
  assert.equal(wrongTool.speed, 1);
  assert.equal(stonePick.breakTicks, 12);
  assert.equal(stonePick.breakSeconds, 0.6);
});

test('axe speed applies to wood-family blocks, but does not affect stone', () => {
  assert.equal(getMiningProfile(BLOCKS.WOOD, 'STONE_AXE').speed, 4);
  assert.equal(getMiningProfile(BLOCKS.PLANKS, 'WOODEN_AXE').speed, 2);
  assert.equal(getMiningProfile(BLOCKS.STONE, 'STONE_AXE').speed, 1);
  assert.equal(getMiningProfile(BLOCKS.WOOD, 'WOODEN_PICKAXE').canHarvest, true);
});

test('unbreakable or non-dropping blocks cannot be mined', () => {
  assert.equal(getMiningProfile(BLOCKS.BEDROCK, 'STONE_PICKAXE').canBreak, false);
  assert.equal(getMiningProfile(BLOCKS.WATER, 'STONE_PICKAXE').canBreak, false);
});

test('sword damage uses the selected weapon only', () => {
  assert.equal(getSelectedWeaponDamage(null), 2);
  assert.equal(getSelectedWeaponDamage('WOODEN_SWORD'), 5);
  assert.equal(getSelectedWeaponDamage('STONE_SWORD'), 8);
});


test('mining rules follow stable block IDs rather than display names', () => {
  const renamed = { ...BLOCKS.IRON_ORE, name: 'Renamed resource display label' };
  const profile = getMiningProfile(renamed, 'WOODEN_PICKAXE');
  assert.equal(profile.requiredTier, 2);
  assert.equal(profile.canHarvest, false);
});


test('zero-hardness plants and torches break on the first simulation tick', () => {
  assert.equal(getMiningProfile(BLOCKS.WHEAT_CROP, null).breakTicks, 0);
  assert.equal(getMiningProfile(BLOCKS.TORCH, null).breakTicks, 0);
  assert.equal(getMiningProfile(BLOCKS.TORCH, null).breakSeconds, 0);
  assert.equal(getMiningProfile(BLOCKS.TORCH, null).damagePerTick, Infinity);
});

test('common block hardness values use the Java reference baseline', () => {
  assert.equal(BLOCKS.GRASS.hardness, 0.6);
  assert.equal(BLOCKS.DIRT.hardness, 0.5);
  assert.equal(BLOCKS.STONE.hardness, 1.5);
  assert.equal(BLOCKS.COBBLESTONE.hardness, 2);
  assert.equal(BLOCKS.WOOD.hardness, 2);
  assert.equal(BLOCKS.PLANKS.hardness, 2);
  assert.equal(BLOCKS.CRAFTING_TABLE.hardness, 2.5);
  assert.equal(BLOCKS.FURNACE.hardness, 3.5);
  assert.equal(BLOCKS.COAL_ORE.hardness, 3);
  assert.equal(BLOCKS.IRON_ORE.hardness, 3);
  assert.equal(BLOCKS.SAND.hardness, 0.5);
  assert.equal(BLOCKS.SANDSTONE.hardness, 0.8);
  assert.equal(BLOCKS.CLAY.hardness, 0.6);
  assert.equal(BLOCKS.FARMLAND.hardness, 0.6);
  assert.equal(BLOCKS.HAY.hardness, 0.5);
  assert.equal(BLOCKS.SNOW.hardness, 0.2);
  assert.equal(getMiningProfile(BLOCKS.SANDSTONE, 'WOODEN_PICKAXE').canHarvest, true);
});


test('mining work reaches exactly one after the required number of fixed ticks', () => {
  const profile=getMiningProfile(BLOCKS.STONE,'STONE_PICKAXE');
  let work=0;
  for(let tick=0;tick<profile.breakTicks-1;tick++)work=advanceMiningWork(work,profile);
  assert.ok(work<1);
  work=advanceMiningWork(work,profile);
  assert.equal(work,1);
});

test('changing the selected tool changes future damage but preserves prior block work', () => {
  const hand=getMiningProfile(BLOCKS.STONE,null);
  const pick=getMiningProfile(BLOCKS.STONE,'STONE_PICKAXE');
  let work=0;
  for(let tick=0;tick<15;tick++)work=advanceMiningWork(work,hand);
  const beforeSwitch=work;
  work=advanceMiningWork(work,pick);
  assert.ok(work>beforeSwitch);
  assert.ok(work<beforeSwitch+pick.damagePerTick+1e-12);
  assert.ok(work<1);
});

test('instant blocks complete with the next simulation tick and invalid profiles add no damage', () => {
  const instant=getMiningProfile(BLOCKS.TORCH,null);
  const invalid=getMiningProfile(BLOCKS.BEDROCK,'STONE_PICKAXE');
  assert.equal(advanceMiningWork(0,instant),1);
  assert.equal(advanceMiningWork(.25,invalid),.25);
});


test('shovels accelerate earth and sand while hoes accelerate leaves and hay', () => {
  assert.equal(getMiningProfile(BLOCKS.DIRT, 'WOODEN_SHOVEL').speed, 2);
  assert.equal(getMiningProfile(BLOCKS.SAND, 'STONE_SHOVEL').speed, 4);
  assert.equal(getMiningProfile(BLOCKS.LEAVES, 'WOODEN_HOE').speed, 2);
  assert.equal(getMiningProfile(BLOCKS.HAY, 'STONE_HOE').speed, 4);
  assert.equal(getMiningProfile(BLOCKS.STONE, 'STONE_SHOVEL').speed, 1);
});

test('selected tool contributes exact per-tick damage before rounded completion ticks', () => {
  const profile = getMiningProfile(BLOCKS.STONE, 'STONE_PICKAXE');
  assert.equal(profile.breakTicks, 12);
  let work = 0;
  for (let tick = 0; tick < 11; tick += 1) work = advanceMiningWork(work, profile);
  assert.ok(work < 1);
  work = advanceMiningWork(work, profile);
  assert.equal(work, 1);
});


test('wooden pickaxe completes coal ore in 45 harvest ticks', () => {
  const profile = getMiningProfile(BLOCKS.COAL_ORE, 'WOODEN_PICKAXE');
  assert.equal(profile.breakTicks, 45);
  assert.ok(Math.abs(profile.damagePerTick - (2 / (3 * 30))) < 1e-12);
});


test('iron tier improves tool speed and can harvest stone and iron ore', () => {
  const ironPick = getMiningProfile(BLOCKS.IRON_ORE, 'IRON_PICKAXE');
  assert.equal(ironPick.canHarvest, true);
  assert.equal(ironPick.correctTool, true);
  assert.equal(ironPick.toolTier, 3);
  assert.equal(ironPick.speed, 6);
  assert.equal(getMiningProfile(BLOCKS.STONE, 'IRON_PICKAXE').speed, 6);
  assert.equal(getMiningProfile(BLOCKS.WOOD, 'IRON_AXE').speed, 6);
  assert.equal(getMiningProfile(BLOCKS.DIRT, 'IRON_SHOVEL').speed, 6);
  assert.equal(getMiningProfile(BLOCKS.LEAVES, 'IRON_HOE').speed, 6);
});

test('iron sword uses the selected weapon damage profile', () => {
  assert.equal(getSelectedWeaponDamage('IRON_SWORD'), 10);
});