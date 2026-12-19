import test from 'node:test';
import assert from 'node:assert/strict';
import { getMaxDurability, normalizeDurability, applyDurabilityDamage } from '../src/systems/item-durability.js';
import { RECIPES, canCraft, craft } from '../src/systems/crafting.js';
import { makeInventory } from '../src/ui/hud.js';

test('wooden and stone tool families have stable durability budgets', () => {
  for (const key of ['WOODEN_PICKAXE','WOODEN_AXE','WOODEN_SHOVEL','WOODEN_HOE','WOODEN_SWORD']) {
    assert.equal(getMaxDurability(key), 59, key);
  }
  for (const key of ['STONE_PICKAXE','STONE_AXE','STONE_SHOVEL','STONE_HOE','STONE_SWORD']) {
    assert.equal(getMaxDurability(key), 131, key);
  }
  for (const key of ['IRON_PICKAXE','IRON_AXE','IRON_SHOVEL','IRON_HOE','IRON_SWORD']) {
    assert.equal(getMaxDurability(key), 250, key);
  }
  assert.equal(getMaxDurability('TORCH'), 0);
});

test('durability damage validates the target and amount', () => {
  assert.equal(applyDurabilityDamage(null).damaged, false);
  assert.equal(applyDurabilityDamage({key:'WOOD',count:2}).damaged, false);
  assert.equal(applyDurabilityDamage({key:'WOODEN_PICKAXE',count:1,durability:10,maxDurability:59},0).damaged, false);
  assert.equal(applyDurabilityDamage({key:'WOODEN_PICKAXE',count:1,durability:10,maxDurability:59},1).durability, 9);
});

test('a newly crafted tool starts at full durability in the pack and hotbar', () => {
  const inventory = makeInventory();
  assert.equal(inventory.add('WOODEN_PICKAXE', 1), true);
  const item = inventory.items.find(entry => entry.key === 'WOODEN_PICKAXE');
  const slot = inventory.slots.find(entry => entry.key === 'WOODEN_PICKAXE');
  assert.equal(item.durability, 59);
  assert.equal(item.maxDurability, 59);
  assert.equal(slot.durability, 59);
  assert.equal(slot.count, 1);
});

test('mining wear synchronizes pack and hotbar and breaks the tool at zero', () => {
  const inventory = makeInventory();
  inventory.add('STONE_PICKAXE', 1);
  for (let i = 0; i < 130; i++) {
    const result = inventory.damageItem('STONE_PICKAXE');
    assert.equal(result.damaged, true);
    assert.equal(result.broken, false);
  }
  assert.equal(inventory.items.find(item => item.key === 'STONE_PICKAXE').durability, 1);
  assert.equal(inventory.slots.find(slot => slot.key === 'STONE_PICKAXE').durability, 1);
  const last = inventory.damageItem('STONE_PICKAXE');
  assert.deepEqual(last, {damaged:true,broken:true,durability:0,maxDurability:131});
  assert.equal(inventory.count('STONE_PICKAXE'), 0);
  assert.equal(inventory.slots.find(slot => slot.key === 'STONE_PICKAXE').count, 0);
});

test('durability survives serialization and restoration', () => {
  const inventory = makeInventory();
  inventory.add('WOODEN_AXE', 1);
  inventory.damageItem('WOODEN_AXE', 17);
  const restored = makeInventory();
  restored.restore(inventory.serialize());
  assert.equal(restored.count('WOODEN_AXE'), 1);
  assert.equal(restored.items.find(item => item.key === 'WOODEN_AXE').durability, 42);
  assert.equal(restored.slots.find(slot => slot.key === 'WOODEN_AXE').durability, 42);
});

test('legacy saves without durability fields restore durable items at full condition', () => {
  const inventory = makeInventory();
  inventory.restore({
    slots: [{key:'WOODEN_SWORD',name:'Wooden Sword',icon:'🗡️',count:1}],
    items: [{key:'WOODEN_SWORD',name:'Wooden Sword',icon:'🗡️',count:1}],
  });
  assert.equal(inventory.items.find(item => item.key === 'WOODEN_SWORD').durability, 59);
  assert.equal(inventory.slots.find(slot => slot.key === 'WOODEN_SWORD').durability, 59);
});

test('a broken tool stays broken after restoration and can be replaced', () => {
  const inventory = makeInventory();
  inventory.add('WOODEN_HOE', 1);
  inventory.damageItem('WOODEN_HOE', 59);
  const restored = makeInventory();
  restored.restore(inventory.serialize());
  assert.equal(restored.count('WOODEN_HOE'), 0);
  assert.equal(restored.items.find(item => item.key === 'WOODEN_HOE').durability, 0);
  assert.equal(restored.add('WOODEN_HOE', 1), true);
  assert.equal(restored.items.find(item => item.key === 'WOODEN_HOE').durability, 59);
});

test('durable tools cannot stack duplicate copies into a shared durability pool', () => {
  const inventory = makeInventory();
  inventory.add('PLANKS', 3);
  inventory.add('STICKS', 2);
  assert.equal(craft(inventory, 'WOODEN_PICKAXE', {nearCraftingTable:true}).ok, true);
  const before = {planks:inventory.count('PLANKS'),sticks:inventory.count('STICKS')};
  const recipe = RECIPES.find(entry => entry.id === 'WOODEN_PICKAXE');
  assert.equal(canCraft(inventory, recipe), false);
  const duplicate = craft(inventory, 'WOODEN_PICKAXE', {nearCraftingTable:true});
  assert.equal(duplicate.ok, false);
  assert.match(duplicate.reason, /already carry this tool/i);
  assert.deepEqual({planks:inventory.count('PLANKS'),sticks:inventory.count('STICKS')}, before);
});

test('inventory assignment preserves the same tool durability when moving hotbar slots', () => {
  const inventory = makeInventory();
  inventory.add('STONE_SWORD', 1);
  inventory.damageItem('STONE_SWORD', 31);
  assert.equal(inventory.assignToSlot('STONE_SWORD', 0), true);
  assert.equal(inventory.slots[0].key, 'STONE_SWORD');
  assert.equal(inventory.slots[0].durability, 100);
  assert.equal(inventory.slots.filter(slot => slot.key === 'STONE_SWORD' && slot.count > 0).length, 1);
});


test('inventory restoration safely normalizes malformed hotbar entries', () => {
  const inventory = makeInventory();
  assert.doesNotThrow(() => inventory.restore({
    slots: [null, 7, {}, {key:'WOODEN_PICKAXE',count:1}],
    items: [null, 'not-an-item', {key:'WOODEN_PICKAXE',count:1}],
  }));
  assert.equal(inventory.slots.length, 9);
  assert.equal(inventory.slots[0].key, 'AIR');
  assert.equal(inventory.slots[1].key, 'AIR');
  assert.equal(inventory.slots[3].key, 'WOODEN_PICKAXE');
  assert.equal(inventory.items.find(item => item.key === 'WOODEN_PICKAXE').durability, 59);
});


test('smelted iron ingots craft the complete iron tool and sword family', () => {
  const inventory = makeInventory();
  const cases = [
    ['IRON_PICKAXE', {IRON_INGOT:3, STICKS:2}],
    ['IRON_AXE', {IRON_INGOT:3, STICKS:2}],
    ['IRON_SHOVEL', {IRON_INGOT:1, STICKS:2}],
    ['IRON_HOE', {IRON_INGOT:2, STICKS:2}],
    ['IRON_SWORD', {IRON_INGOT:2, STICKS:1}],
  ];
  for (const [recipeId, ingredients] of cases) {
    for (const [key, count] of Object.entries(ingredients)) inventory.add(key, count);
    const result = craft(inventory, recipeId, {nearCraftingTable:true});
    assert.equal(result.ok, true, recipeId);
    assert.equal(inventory.count(recipeId), 1, recipeId);
    assert.equal(inventory.items.find(item => item.key === recipeId).durability, 250, recipeId);
  }
});