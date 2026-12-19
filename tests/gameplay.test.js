import test from 'node:test';
import assert from 'node:assert/strict';
import { RECIPES, craft, canCraft } from '../src/systems/crafting.js';

function inventory(seed={}){return {items:{...seed},count(k){return this.items[k]||0;},take(k,n){if(this.count(k)<n)return false;this.items[k]-=n;return true;},add(k,n){this.items[k]=(this.items[k]||0)+n;}};}

test('hand crafting consumes ingredients and creates the correct output',()=>{
  const inv=inventory({WOOD:2});
  assert.equal(canCraft(inv,RECIPES.find(r=>r.id==='PLANKS')),true);
  const result=craft(inv,'PLANKS');
  assert.equal(result.ok,true);assert.equal(inv.count('WOOD'),1);assert.equal(inv.count('PLANKS'),4);
});

test('advanced tools require a nearby crafting table',()=>{
  const inv=inventory({PLANKS:3,STICKS:2});
  assert.equal(craft(inv,'WOODEN_PICKAXE').ok,false);
  assert.equal(craft(inv,'WOODEN_PICKAXE',{nearCraftingTable:true}).ok,true);
  assert.equal(inv.count('WOODEN_PICKAXE'),1);
});

test('smelting requires a furnace and consumes ore plus fuel',()=>{
  const inv=inventory({IRON_ORE:1,COAL:1});
  assert.equal(craft(inv,'IRON_INGOT',{nearFurnace:false}).ok,false);
  assert.equal(craft(inv,'IRON_INGOT',{nearFurnace:true}).ok,true);
  assert.equal(inv.count('IRON_INGOT'),1);assert.equal(inv.count('COAL'),0);
});

test('recipe identifiers are unique',()=>{
  const ids=RECIPES.map(r=>r.id);assert.equal(new Set(ids).size,ids.length);
});

test('player inventory keeps hotbar stacks and backpack counts synchronized', async()=>{
  const {makeInventory}=await import('../src/ui/hud.js');
  const inv=makeInventory();
  assert.equal(inv.count('WOOD'),8);
  assert.equal(inv.slots.find(s=>s.key==='WOOD').count,8);
  assert.equal(inv.take('WOOD',3),true);
  assert.equal(inv.count('WOOD'),5);
  assert.equal(inv.slots.find(s=>s.key==='WOOD').count,5);
  inv.add('CRAFTING_TABLE',1);
  assert.equal(inv.count('CRAFTING_TABLE'),1);
  assert.ok(inv.slots.some(s=>s.key==='CRAFTING_TABLE'&&s.count===1));
});


test('crafted tools are assigned to an available hotbar slot so they can be selected', async()=>{
  const {makeInventory}=await import('../src/ui/hud.js');
  const inv=makeInventory();
  inv.add('WOODEN_PICKAXE',1);
  const slot=inv.slots.find(s=>s.key==='WOODEN_PICKAXE');
  assert.ok(slot);
  assert.equal(slot.count,1);
  assert.equal(slot.name,'Wooden Pickaxe');
  inv.add('STONE_SWORD',1);
  assert.ok(inv.slots.some(s=>s.key==='STONE_SWORD'&&s.count===1));
});

test('inventory item assignment swaps hotbar entries without duplicating a key', async()=>{
  const {makeInventory}=await import('../src/ui/hud.js');
  const inv=makeInventory();
  inv.add('WOODEN_PICKAXE',1);
  const toolSlot=inv.slots.findIndex(slot=>slot.key==='WOODEN_PICKAXE');
  assert.ok(toolSlot>=0);
  assert.equal(inv.assignToSlot('WOODEN_PICKAXE',0),true);
  assert.equal(inv.slots[0].key,'WOODEN_PICKAXE');
  assert.equal(inv.slots.filter(slot=>slot.key==='WOODEN_PICKAXE').length,1);
  assert.equal(inv.slots[toolSlot].key,'GRASS');
  assert.equal(inv.count('GRASS'),32);
  assert.equal(inv.count('WOODEN_PICKAXE'),1);
});

test('inventory item assignment rejects empty stacks and invalid hotbar positions', async()=>{
  const {makeInventory}=await import('../src/ui/hud.js');
  const inv=makeInventory();
  assert.equal(inv.assignToSlot('STONE_PICKAXE',0),false);
  assert.equal(inv.assignToSlot('GRASS',-1),false);
  assert.equal(inv.assignToSlot('GRASS',99),false);
});


test('zero-count hotbar entries are visually and logically unequipped', async()=>{
  const {HUD,makeInventory}=await import('../src/ui/hud.js');
  const inv=makeInventory();
  inv.slots[0].count=0;
  const hud=Object.create(HUD.prototype);
  hud.inventory=inv;hud.selected=0;
  assert.equal(hud.selectedItem(),null);
  inv.add('STONE_PICKAXE',1);
  const pickaxeIndex=inv.slots.findIndex(slot=>slot.key==='STONE_PICKAXE');
  hud.selected=pickaxeIndex;
  assert.equal(hud.selectedItem().key,'STONE_PICKAXE');
});


test('wooden and stone shovels and hoes are craftable and enter the real hotbar inventory', async () => {
  const { makeInventory } = await import('../src/ui/hud.js');
  const cases = [
    ['WOODEN_SHOVEL', { PLANKS: 1, STICKS: 2 }],
    ['WOODEN_HOE', { PLANKS: 2, STICKS: 2 }],
    ['STONE_SHOVEL', { COBBLESTONE: 1, STICKS: 2 }],
    ['STONE_HOE', { COBBLESTONE: 2, STICKS: 2 }],
  ];
  const inv = makeInventory();
  for (const [recipeId, ingredients] of cases) {
    for (const [key, count] of Object.entries(ingredients)) inv.add(key, count);
    const result = craft(inv, recipeId, { nearCraftingTable: true });
    assert.equal(result.ok, true, recipeId);
    assert.equal(inv.count(recipeId), 1, recipeId);
    assert.ok(inv.slots.some(slot => slot.key === recipeId && slot.count === 1), `${recipeId} should be equipable`);
  }
});