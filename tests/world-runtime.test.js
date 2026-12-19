import test from 'node:test';
import assert from 'node:assert/strict';
import { BLOCKS } from '../src/core/config.js';

test('VoxelWorld collision support respects a Y ceiling and invalidates after place/break', async t => {
  let THREE;
  try {
    THREE = await import('three');
  } catch {
    t.skip('Three.js is not installed; this runtime integration test runs after npm ci');
    return;
  }

  const previousDocument = globalThis.document;
  globalThis.document = {
    createElement(name) {
      assert.equal(name, 'canvas');
      return {
        width: 0,
        height: 0,
        getContext() {
          return { imageSmoothingEnabled: true, fillStyle: '', fillRect() {} };
        },
      };
    },
  };

  let world;
  try {
    const { VoxelWorld } = await import('../src/world/world.js');
    const scene = { add() {}, remove() {} };
    world = new VoxelWorld(scene, 12345);
    const x = 2.25, z = -3.4;
    const ground = world.getCollisionSurface(x, z);
    assert.ok(ground, 'procedural terrain should provide a support surface');

    const lower = world.getCollisionSurface(x, z, ground.y - 0.01);
    assert.ok(lower === null || lower.y <= ground.y - 0.01 + 1e-6);
    const allowed = world.getCollisionSurface(x, z, ground.y + 0.01);
    assert.equal(allowed?.blockY, ground.blockY);

    const overheadY = Math.min(63, ground.blockY + 5);
    assert.ok(overheadY > ground.blockY);
    assert.equal(world.setBlock(Math.floor(x), overheadY, Math.floor(z), BLOCKS.STONE.id), true);
    assert.equal(world.getCollisionSurface(x, z)?.blockY, overheadY);
    assert.equal(world.getCollisionSurface(x, z, ground.y + 0.01)?.blockY, ground.blockY);

    assert.equal(world.breakBlock(Math.floor(x), overheadY, Math.floor(z)), BLOCKS.STONE.id);
    assert.equal(world.getCollisionSurface(x, z)?.blockY, ground.blockY);
  } finally {
    world?.dispose();
    if (previousDocument === undefined) delete globalThis.document;
    else globalThis.document = previousDocument;
  }
});