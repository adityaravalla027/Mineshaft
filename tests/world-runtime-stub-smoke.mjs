import assert from 'node:assert/strict';
import { BLOCKS } from '../src/core/config.js';
import { VoxelWorld } from '../src/world/world.js';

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
  const scene = { add() {}, remove() {} };
  world = new VoxelWorld(scene, 12345);
  const x = 2.25;
  const z = -3.4;
  const ground = world.getCollisionSurface(x, z);
  assert.ok(ground, 'seeded terrain should expose a collision surface');

  const lower = world.getCollisionSurface(x, z, ground.y - 0.01);
  assert.ok(lower === null || lower.y <= ground.y - 0.01 + 1e-6);

  const overheadY = Math.min(63, ground.blockY + 5);
  assert.equal(world.setBlock(Math.floor(x), overheadY, Math.floor(z), BLOCKS.STONE.id), true);
  assert.equal(world.getCollisionSurface(x, z)?.blockY, overheadY);
  assert.equal(world.getCollisionSurface(x, z, ground.y + 0.01)?.blockY, ground.blockY);

  assert.equal(world.breakBlock(Math.floor(x), overheadY, Math.floor(z)), BLOCKS.STONE.id);
  assert.equal(world.getCollisionSurface(x, z)?.blockY, ground.blockY);

  const invalidatedSurface = world.getCollisionSurface(x, z);
  assert.deepEqual(invalidatedSurface, ground);

  // Exercise the world's real mesh-job queue with a manually completed test
  // chunk. No fake renderer or generated mesh data is used by the product.
  world.updateStreaming(0, 0, 0);
  const meshChunk = world.getChunk(0, 0);
  const meshChunkKey = world.key(0, 0);
  world.generationPending.delete(meshChunkKey);
  world.generationOrderDirty = true;
  meshChunk.generated = true;
  meshChunk.generationStage = 'complete';
  meshChunk.setLocal(0, 60, 0, BLOCKS.STONE.id);
  let chunkMapIterations = 0;
  const originalValues = world.chunks.values.bind(world.chunks);
  world.chunks.values = function* () { chunkMapIterations++; yield* originalValues(); };
  const gridHit = world.pickBlock({ origin: { x: -0.5, y: 60.5, z: 0.5 }, direction: { x: 1, y: 0, z: 0 }, maxDistance: 4.5 });
  assert.equal(gridHit?.x, 0);
  assert.equal(gridHit?.y, 60);
  assert.equal(gridHit?.z, 0);
  assert.equal(gridHit?.id, BLOCKS.STONE.id);
  assert.deepEqual(gridHit?.normal, { x: -1, y: 0, z: 0 });
  assert.equal(gridHit?.distance, 0.5);
  assert.equal(meshChunk.mesh, null, 'voxel picking works before a chunk mesh exists');
  assert.equal(chunkMapIterations, 0, 'voxel DDA does not iterate the chunk map');
  world.chunks.values = originalValues;
  world.updateStreaming(0, 0, 0);
  assert.equal(meshChunk.mesh, null, 'zero mesh budget must not execute mesh planes');
  assert.equal(world.meshBuilds.has(meshChunkKey), true, 'dirty completed chunk enters the resumable mesh queue');
  const firstMeshResult = world.updateStreaming(0, 0, 1000);
  assert.ok(firstMeshResult.meshesBuilt >= 1);
  assert.ok(meshChunk.mesh);
  const firstVisibleMesh = meshChunk.mesh;
  const firstVisibleGeometry = firstVisibleMesh.geometry;
  meshChunk.setLocal(0, 60, 0, BLOCKS.DIRT.id);
  world.updateStreaming(0, 0, 0);
  assert.equal(meshChunk.mesh, firstVisibleMesh, 'edit must keep the previous visible mesh until the new one is complete');
  const secondMeshResult = world.updateStreaming(0, 0, 1000);
  assert.ok(secondMeshResult.meshesBuilt >= 1);
  assert.notEqual(meshChunk.mesh, firstVisibleMesh);
  assert.equal(firstVisibleGeometry.disposed, true);
  const postEditHit = world.pickBlock({ origin: { x: -0.5, y: 60.5, z: 0.5 }, direction: { x: 1, y: 0, z: 0 }, maxDistance: 4.5 });
  assert.equal(postEditHit?.id, BLOCKS.DIRT.id, 'voxel data, not stale mesh geometry, determines the picked block');
  console.log(JSON.stringify({
    status: 'WORLD_RUNTIME_STUB_SMOKE_OK',
    supportBlockY: ground.blockY,
    supportHeight: ground.y,
    editPlacedAndBroken: true,
    yCeilingHonoured: true,
    collisionCacheRestored: true,
    worldMeshQueueHonoursZeroBudget: true,
    worldMeshQueuePublishesCompletedJobs: true,
    worldMeshEditsKeepOldMeshUntilSwap: true,
    voxelDdaHitsWithoutMeshes: true,
    pickingUsesAuthoritativeVoxelData: true,
    renderer: 'not exercised (Three.js constructor/disposal stand-in only)',
  }, null, 2));
} finally {
  world?.dispose();
  if (previousDocument === undefined) delete globalThis.document;
  else globalThis.document = previousDocument;
}