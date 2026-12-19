import test from 'node:test';
import assert from 'node:assert/strict';
import { BLOCKS } from '../src/core/config.js';
import { getBlockSelectionShapes, SELECTION_SHAPE_CONTRACT } from '../src/engine/selection-shapes.js';
import { getBlockCollisionShapes } from '../src/engine/collision-shapes.js';

test('ordinary solid blocks use a full-cube selection box', () => {
  const [shape] = getBlockSelectionShapes(BLOCKS.STONE.id);
  assert.deepEqual(shape, { minX: 0, minY: 0, minZ: 0, maxX: 1, maxY: 1, maxZ: 1 });
});

test('air and fluids have no selectable shape', () => {
  assert.deepEqual(getBlockSelectionShapes(BLOCKS.AIR.id), []);
  assert.deepEqual(getBlockSelectionShapes(BLOCKS.WATER.id), []);
});

test('farmland selection shape ends at fifteen-sixteenths block height', () => {
  const [shape] = getBlockSelectionShapes(BLOCKS.FARMLAND.id);
  assert.equal(shape.maxY, 15 / 16);
});

test('plants can have selection shapes without movement collision shapes', () => {
  assert.ok(getBlockSelectionShapes(BLOCKS.WHEAT_CROP.id).length > 0);
  assert.deepEqual(getBlockCollisionShapes(BLOCKS.WHEAT_CROP.id), []);
  assert.ok(getBlockSelectionShapes(BLOCKS.TORCH.id).length > 0);
  assert.deepEqual(getBlockCollisionShapes(BLOCKS.TORCH.id), []);
});

test('torch selection remains narrower than its containing block cell', () => {
  const [shape] = getBlockSelectionShapes(BLOCKS.TORCH.id);
  assert.ok(shape.minX > 0 && shape.maxX < 1);
  assert.ok(shape.minZ > 0 && shape.maxZ < 1);
  assert.ok(shape.maxY < 1);
});

test('selection shape contract explicitly separates selection from collision', () => {
  assert.equal(SELECTION_SHAPE_CONTRACT.coordinateSpace, 'block-local');
  assert.equal(SELECTION_SHAPE_CONTRACT.collisionIndependent, true);
});

test('all wheat growth stages remain selectable plants without player collision', async () => {
  const { getBlockSelectionShapes } = await import('../src/engine/selection-shapes.js');
  const { getBlockCollisionShapes } = await import('../src/engine/collision-shapes.js');
  for (const block of [BLOCKS.WHEAT_CROP, BLOCKS.WHEAT_CROP_1, BLOCKS.WHEAT_CROP_2, BLOCKS.WHEAT_CROP_3, BLOCKS.WHEAT_CROP_4]) {
    assert.ok(getBlockSelectionShapes(block.id).length > 0, `${block.name} should be selectable`);
    assert.deepEqual(getBlockCollisionShapes(block.id), [], `${block.name} should not block movement`);
  }
});