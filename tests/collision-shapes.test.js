import test from 'node:test';
import assert from 'node:assert/strict';
import { BLOCKS } from '../src/core/config.js';
import {
  COLLISION_SHAPE_CONTRACT,
  getBlockCollisionShapes,
  getBlockCollisionTop,
  intersectsBlockCollision,
  findCollisionSurface,
  CollisionColumnCache,
  getCollisionShapeTopAtPoint,
  getCollisionLevels,
  resolveGroundFallback,
} from '../src/engine/collision-shapes.js';

const inside = { minX: 0.1, minY: 0.1, minZ: 0.1, maxX: 0.9, maxY: 0.9, maxZ: 0.9 };

test('solid full-cube blocks and leaves use a unit collision box', () => {
  assert.equal(getBlockCollisionShapes(BLOCKS.STONE.id).length, 1);
  assert.equal(getBlockCollisionShapes(BLOCKS.LEAVES.id).length, 1);
  assert.deepEqual(getBlockCollisionShapes(BLOCKS.STONE.id)[0], {
    minX: 0, minY: 0, minZ: 0, maxX: 1, maxY: 1, maxZ: 1,
  });
  assert.equal(intersectsBlockCollision(inside, BLOCKS.STONE.id, 0, 0, 0), true);
});

test('farmland uses its 15/16-block collision height', () => {
  const shape = getBlockCollisionShapes(BLOCKS.FARMLAND.id)[0];
  assert.equal(shape.maxY, 15 / 16);
  const belowTop = { ...inside, minY: 0.92, maxY: 1.4 };
  const aboveTop = { ...inside, minY: 0.94, maxY: 1.4 };
  assert.equal(intersectsBlockCollision(belowTop, BLOCKS.FARMLAND.id, 0, 0, 0), true);
  assert.equal(intersectsBlockCollision(aboveTop, BLOCKS.FARMLAND.id, 0, 0, 0), false);
});

test('air, water, crops and torches have no player collision shape', () => {
  for (const id of [BLOCKS.AIR.id, BLOCKS.WATER.id, BLOCKS.WHEAT_CROP.id, BLOCKS.TORCH.id]) {
    assert.deepEqual(getBlockCollisionShapes(id), []);
    assert.equal(intersectsBlockCollision(inside, id, 0, 0, 0), false);
  }
});

test('exactly touching a full-cube face is not penetration; small overlap is', () => {
  const touching = { minX: 0.2, minY: 0.1, minZ: 0.1, maxX: 1, maxY: 0.9, maxZ: 0.9 };
  const overlapping = { ...touching, maxX: 1.001 };
  assert.equal(intersectsBlockCollision(touching, BLOCKS.STONE.id, 1, 0, 0), false);
  assert.equal(intersectsBlockCollision(overlapping, BLOCKS.STONE.id, 1, 0, 0), true);
});

test('collision query validates world AABBs, integer block coordinates and epsilon', () => {
  assert.throws(() => intersectsBlockCollision(null, BLOCKS.STONE.id, 0, 0, 0), /finite AABB/);
  assert.throws(() => intersectsBlockCollision({ ...inside, minX: 2 }, BLOCKS.STONE.id, 0, 0, 0), /minima/);
  assert.throws(() => intersectsBlockCollision(inside, BLOCKS.STONE.id, 0.5, 0, 0), /block coordinates/);
  assert.equal(COLLISION_SHAPE_CONTRACT.units, 'blocks');
});


test('surface-height queries use the upper face of the highest collision box', () => {
  assert.equal(getBlockCollisionTop(BLOCKS.STONE.id), 1);
  assert.equal(getBlockCollisionTop(BLOCKS.FARMLAND.id), 15 / 16);
  assert.equal(getBlockCollisionTop(BLOCKS.WATER.id), null);
  assert.equal(getBlockCollisionTop(BLOCKS.WHEAT_CROP.id), null);
});


test('collision surface query finds terrain and partial-block tops at the sample point', () => {
  const columns = new Map([
    ['2,10,3', BLOCKS.STONE.id],
    ['2,11,3', BLOCKS.FARMLAND.id],
  ]);
  const surface = findCollisionSurface({
    getBlock: (x, y, z) => columns.get(`${x},${y},${z}`) || BLOCKS.AIR.id,
    x: 2.5, z: 3.5, estimateY: 10, worldHeight: 32, searchAbove: 4, searchBelow: 4,
  });
  assert.deepEqual(surface, { x: 2, z: 3, blockY: 11, y: 11 + 15 / 16, blockId: BLOCKS.FARMLAND.id });
});

test('collision surface query falls back to the full column for deep edits', () => {
  let calls = 0;
  const surface = findCollisionSurface({
    getBlock: (x, y, z) => { calls++; return y === 2 ? BLOCKS.STONE.id : BLOCKS.AIR.id; },
    x: -0.2, z: 4.25, estimateY: 30, worldHeight: 40, searchAbove: 2, searchBelow: 2,
  });
  assert.equal(surface.y, 3);
  assert.equal(surface.x, -1);
  assert.ok(calls > 5);
});

test('collision surface query validates inputs and returns null for empty columns', () => {
  assert.equal(findCollisionSurface({ getBlock: () => BLOCKS.AIR.id, x: 1, z: 2, estimateY: 10, worldHeight: 32 }), null);
  assert.throws(() => findCollisionSurface({ getBlock: 1, x: 0, z: 0, estimateY: 0, worldHeight: 10 }), /getBlock/);
  assert.throws(() => findCollisionSurface({ getBlock() {}, x: Infinity, z: 0, estimateY: 0, worldHeight: 10 }), /finite/);
});


test('collision column cache reuses data, refreshes LRU order and evicts oldest columns', () => {
  const cache = new CollisionColumnCache(2);
  let created = 0;
  const column = key => cache.getOrCreate(key, 0, () => { created++; return new Uint8Array([key]); });
  assert.equal(column(1)[0], 1);
  column(2);
  column(1); // Refresh key 1, making key 2 least recently used.
  column(3);
  assert.equal(cache.size, 2);
  assert.equal(column(1)[0], 1);
  assert.equal(column(2)[0], 2); // Evicted key 2 is recreated.
  assert.equal(created, 4);
});

test('collision column cache invalidates edited columns and validates loaders', () => {
  const cache = new CollisionColumnCache(4);
  let created = 0;
  const load = () => { created++; return new Uint8Array([1, 2, 3]); };
  cache.getOrCreate(-2, 5, load);
  cache.getOrCreate(-2, 5, load);
  assert.equal(created, 1);
  assert.equal(cache.invalidate(-2, 5), true);
  cache.getOrCreate(-2, 5, load);
  assert.equal(created, 2);
  assert.throws(() => cache.getOrCreate(0, 0, () => []), /Uint8Array/);
  assert.throws(() => cache.getOrCreate(0.5, 0, load), /safe integer/);
});


test('point surface selection chooses the highest overlapping box in multipart geometry', () => {
  const shapes = [
    { minX: 0, minY: 0, minZ: 0, maxX: 1, maxY: 0.5, maxZ: 1 },
    { minX: 0.25, minY: 0, minZ: 0.25, maxX: 0.75, maxY: 0.75, maxZ: 0.75 },
    { minX: 0.75, minY: 0, minZ: 0.75, maxX: 1, maxY: 1, maxZ: 1 },
  ];
  assert.equal(getCollisionShapeTopAtPoint(shapes, 0.5, 0.5), 0.75);
  assert.equal(getCollisionShapeTopAtPoint(shapes, 0.9, 0.9), 1);
  assert.throws(() => getCollisionShapeTopAtPoint(shapes, 1, 0.5), /inside the unit block/);
});


test('surface search respects a fractional height ceiling even for partial block tops', () => {
  const columns = new Map([
    ['0,4,0', BLOCKS.FARMLAND.id],
    ['0,1,0', BLOCKS.STONE.id],
  ]);
  const find = maxY => findCollisionSurface({
    getBlock: (x, y, z) => columns.get(`${x},${y},${z}`) || BLOCKS.AIR.id,
    x: 0.5, z: 0.5, estimateY: 4, worldHeight: 8, searchAbove: 0, searchBelow: 7, maxY,
  });
  // The pure helper is extended below to support the same maxY contract.
  assert.equal(find(4.5)?.blockY, 1);
  assert.equal(find(4.95)?.blockY, 4);
});


test('collision level lists cache descending non-empty support candidates per immutable column', () => {
  const column = new Uint8Array(12);
  column[1] = BLOCKS.STONE.id;
  column[3] = BLOCKS.WATER.id;
  column[5] = BLOCKS.FARMLAND.id;
  column[8] = BLOCKS.TORCH.id;
  column[10] = BLOCKS.LEAVES.id;
  const levels = getCollisionLevels(column);
  assert.deepEqual([...levels], [10, 5, 1]);
  assert.equal(Object.isFrozen(levels), true);
  assert.equal(getCollisionLevels(column), levels, 'same immutable column should reuse its candidate list');
  assert.throws(() => getCollisionLevels([]), /Uint8Array/);
});


test('procedural ground fallback never pushes an actor upward beyond its support ceiling', () => {
  assert.equal(resolveGroundFallback(32, 34, 33), 32, 'lower terrain remains a valid fallback');
  assert.equal(resolveGroundFallback(35, 34, 33), 33, 'terrain above the permitted step keeps current actor height');
  assert.equal(resolveGroundFallback(35, Infinity, 33), 35, 'unbounded spawn query may use procedural terrain');
  assert.throws(() => resolveGroundFallback(Infinity, 34, 33), /finite/);
  assert.throws(() => resolveGroundFallback(35, NaN, 33), /maximum support/);
});