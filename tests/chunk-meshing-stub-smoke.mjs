import assert from 'node:assert/strict';
import { Chunk } from '../src/world/chunk.js';
import { BLOCKS } from '../src/core/config.js';

const sceneObjects = new Set();
const scene = {
  add(object) { sceneObjects.add(object); },
  remove(object) { sceneObjects.delete(object); },
};
let chunk;
const world = {
  scene,
  material: { name: 'opaque-test-material' },
  waterMaterial: { name: 'water-test-material' },
  atlas: { tileUV: () => [0, 0, 1, 1] },
  generator: { heightAt: () => 0, biomeAt: () => 'test', blockAt: () => BLOCKS.AIR.id, treeAt: () => false },
  getBlock(x, y, z) { return chunk.getLocal(x, y, z); },
};
chunk = new Chunk(world, 0, 0);
chunk.generated = true;
chunk.setLocal(0, 0, 0, BLOCKS.STONE.id);

let stepCalls = 0;
let completed = false;
while (!completed) {
  completed = chunk.stepRebuild(1);
  stepCalls++;
  assert.ok(stepCalls <= 100, 'a single cube rebuild should complete in 99 mesh planes');
}
assert.equal(stepCalls, 99);
assert.ok(chunk.mesh, 'completed chunk has an opaque mesh');
assert.equal(chunk.mesh.geometry.attributes.position.array.length, 72, 'one isolated cube produces six quads');
assert.equal(chunk.dirty, false);
const firstMesh = chunk.mesh;
const firstGeometry = firstMesh.geometry;

// Begin a replacement, then edit the chunk mid-build. The active build must
// restart from the newer voxel revision while the previous mesh remains live.
assert.equal(chunk.stepRebuild(1), false);
chunk.setLocal(1, 0, 0, BLOCKS.DIRT.id);
assert.equal(chunk.mesh, firstMesh, 'old visible mesh remains until replacement is complete');
let restartedSlices = 0;
while (!chunk.stepRebuild(1)) {
  restartedSlices++;
  assert.equal(chunk.mesh, firstMesh, 'stale/incomplete geometry must never be published');
  assert.ok(restartedSlices <= 99);
}
assert.notEqual(chunk.mesh, firstMesh);
assert.equal(firstGeometry.disposed, true, 'old geometry is disposed only after replacement');
assert.equal(chunk.mesh.geometry.attributes.position.array.length, 120, 'two adjacent differently textured blocks retain ten visible quads');
assert.equal(sceneObjects.size, 1, 'only the completed opaque mesh remains attached');

const revision = chunk.voxelRevision;
chunk.setLocal(1, 0, 0, BLOCKS.DIRT.id);
assert.equal(chunk.voxelRevision, revision, 'writing an unchanged block does not invalidate geometry');

chunk.dispose();
assert.equal(sceneObjects.size, 0);
console.log(JSON.stringify({
  status: 'INCREMENTAL_CHUNK_MESH_STUB_SMOKE_OK',
  isolatedCubeMeshPlanes: stepCalls,
  editDuringBuildRestarted: true,
  oldMeshVisibleUntilAtomicSwap: true,
  oldGeometryDisposedAfterSwap: true,
  adjacentCubePositionFloats: 120,
  renderer: 'not exercised (test-only Three.js geometry stand-in)',
}, null, 2));