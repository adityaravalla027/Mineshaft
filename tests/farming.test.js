import test from 'node:test';
import assert from 'node:assert/strict';
import { BLOCKS } from '../src/core/config.js';
import { FarmingSystem } from '../src/systems/farming.js';

function world() {
  const blocks = new Map();
  const key = (x,y,z) => `${x},${y},${z}`;
  return { blocks, getBlock(x,y,z) { return blocks.get(key(x,y,z)) ?? BLOCKS.AIR.id; }, setBlock(x,y,z,id) { blocks.set(key(x,y,z),id); return true; } };
}

test('wheat grows one persisted block stage at a time when farmland is watered', () => {
  const w=world(), farm=new FarmingSystem({growthSeconds:2,scanRadius:2});
  w.setBlock(0,4,0,BLOCKS.FARMLAND.id); w.setBlock(0,5,0,BLOCKS.WHEAT_CROP.id); w.setBlock(1,4,0,BLOCKS.WATER.id);
  assert.equal(farm.update(w,0,0,1),0);
  assert.equal(farm.update(w,0,0,1),1);
  assert.equal(w.getBlock(0,5,0),BLOCKS.WHEAT_CROP_1.id);
});

test('unwatered crops do not grow', () => {
  const w=world(), farm=new FarmingSystem({growthSeconds:1,scanRadius:2});
  w.setBlock(0,4,0,BLOCKS.FARMLAND.id); w.setBlock(0,5,0,BLOCKS.WHEAT_CROP.id);
  farm.update(w,0,0,4);
  assert.equal(w.getBlock(0,5,0),BLOCKS.WHEAT_CROP.id);
});

test('mature crops stop growing and stage lookup is stable', () => {
  const w=world(), farm=new FarmingSystem({growthSeconds:1,scanRadius:2});
  w.setBlock(0,4,0,BLOCKS.FARMLAND.id); w.setBlock(0,5,0,BLOCKS.WHEAT_CROP_4.id); w.setBlock(1,4,0,BLOCKS.WATER.id);
  assert.equal(FarmingSystem.stage(BLOCKS.WHEAT_CROP_4.id),4);
  assert.equal(farm.update(w,0,0,3),0);
  assert.equal(w.getBlock(0,5,0),BLOCKS.WHEAT_CROP_4.id);
});

test('invalid farming update inputs are rejected', () => {
  const farm=new FarmingSystem();
  assert.throws(()=>farm.update(null,0,0,1),/invalid farming update/);
  assert.throws(()=>new FarmingSystem({growthSeconds:0}),/growthSeconds/);
});


test('partial wheat growth progress survives save and restore', () => {
  const w=world(), first=new FarmingSystem({growthSeconds:4,scanRadius:2});
  w.setBlock(0,4,0,BLOCKS.FARMLAND.id); w.setBlock(0,5,0,BLOCKS.WHEAT_CROP.id); w.setBlock(1,4,0,BLOCKS.WATER.id);
  first.update(w,0,0,2);
  const saved=first.serialize();
  assert.deepEqual(saved, [['0,5,0',2]]);
  const restored=new FarmingSystem({growthSeconds:4,scanRadius:2});
  assert.equal(restored.restore(saved),1);
  assert.equal(restored.update(w,0,0,2),1);
  assert.equal(w.getBlock(0,5,0),BLOCKS.WHEAT_CROP_1.id);
});

test('farming restore rejects malformed, out-of-range and duplicate progress safely', () => {
  const farm=new FarmingSystem({growthSeconds:4});
  const restored=farm.restore([
    ['1,2,3',1], ['1,2,3',2], ['bad',1], ['1,2,3',4], ['1,2,3',-1], ['1.5,2,3',1], ['1,2,3',Infinity]
  ]);
  assert.equal(restored,2);
  assert.deepEqual(farm.serialize(), [['1,2,3',2]]);
});

test('removed crops and untillled soil discard stale growth progress', () => {
  const w=world(), farm=new FarmingSystem({growthSeconds:5,scanRadius:2});
  w.setBlock(0,4,0,BLOCKS.FARMLAND.id); w.setBlock(0,5,0,BLOCKS.WHEAT_CROP.id); w.setBlock(1,4,0,BLOCKS.WATER.id);
  farm.update(w,0,0,2);
  w.setBlock(0,5,0,BLOCKS.AIR.id);
  farm.update(w,0,0,1);
  assert.deepEqual(farm.serialize(), []);
  w.setBlock(0,5,0,BLOCKS.WHEAT_CROP.id);
  farm.update(w,0,0,1);
  assert.deepEqual(farm.serialize(), [['0,5,0',1]]);
  w.setBlock(0,4,0,BLOCKS.DIRT.id);
  farm.update(w,0,0,1);
  assert.deepEqual(farm.serialize(), []);
});