import test from 'node:test';
import assert from 'node:assert/strict';
import {
  WORLD_COORDINATE_CONTRACT,
  blockCoordinate,
  blockPosition,
  chunkCoordinate,
  chunkPosition,
} from '../src/engine/coordinates.js';
import { createVoxelIdMap, MAATI_BLOCK_REGISTRY_VERSION, validateSerializedVoxelIdMap } from '../src/engine/voxel-id-map.js';
import {
  WORLD_PORT_CONTRACT,
  WORLD_PORT_ACCESS,
  createLegacyWorldPort,
  validateWorldPort,
  validateBlockHit,
  validateCollisionSurface,
} from '../src/engine/world-port.js';

test('world coordinates use blocks, Y-up, and negative-safe floor addressing', () => {
  assert.equal(WORLD_COORDINATE_CONTRACT.units, 'blocks');
  assert.equal(WORLD_COORDINATE_CONTRACT.axisY, 'up-positive');
  assert.equal(blockCoordinate(-0.001), -1);
  assert.deepEqual(blockPosition(1.9, 4.2, -0.01), { x: 1, y: 4, z: -1 });
  assert.deepEqual(chunkPosition(-0.01, -16, 16), { x: -1, z: -1 });
  assert.equal(chunkCoordinate(-16.001, 16), -2);
});

test('coordinate conversion rejects invalid inputs instead of silently corrupting positions', () => {
  assert.throws(() => blockCoordinate(Number.NaN), /finite number/);
  assert.throws(() => chunkCoordinate(2, 0), /positive integer/);
  assert.throws(() => chunkCoordinate(Infinity, 16), /finite number/);
});

test('world-port validator reports missing methods and bad contracts', () => {
  const result = validateWorldPort({ contract: 'wrong', coordinates: {} });
  assert.equal(result.valid, false);
  assert.ok(result.errors.some(error => error.includes('contract')));
  assert.ok(result.errors.some(error => error.includes('getBlock')));
});

test('legacy adapter forwards the complete gameplay port to one authoritative world', () => {
  const calls = [];
  const fakeWorld = {
    seed: 123,
    engine: { id: 'fake-legacy', version: 'test', renderer: 'none' },
    getBlock: (...args) => (calls.push(['getBlock', ...args]), 7),
    setBlock: (...args) => (calls.push(['setBlock', ...args]), true),
    breakBlock: (...args) => (calls.push(['breakBlock', ...args]), 7),
    pickBlock: query => (calls.push(['pickBlock', query]), ({ x: 1, y: 2, z: 3, id: 7, normal: { x: 0, y: 1, z: 0 }, point: { x: 1.5, y: 3, z: 3.5 }, distance: 2 })),
    generator: { heightAt: (...args) => (calls.push(['heightAt', ...args]), 18) },
    getCollisionSurface: (...args) => (calls.push(['getCollisionSurface', ...args]), ({ x: 4, z: 5, blockY: 18, y: 18.9375, blockId: 19 })),
    loadAround: (...args) => (calls.push(['loadAround', ...args]), 9),
    updateStreaming: (...args) => (calls.push(['updateStreaming', ...args]), 2),
    serializeEdits: () => (calls.push(['serializeEdits']), [['1,2,3', 7]]),
    restoreEdits: entries => calls.push(['restoreEdits', entries]),
    dispose: () => calls.push(['dispose']),
  };
  const port = createLegacyWorldPort(fakeWorld);
  assert.equal(port.contract, WORLD_PORT_CONTRACT);
  assert.deepEqual(port.access, WORLD_PORT_ACCESS);
  assert.equal(port.seed, 123);
  assert.equal(port.getBlock(1, 2, 3), 7);
  assert.equal(port.setBlock(1, 2, 3, 4), true);
  assert.equal(port.breakBlock(1, 2, 3), 7);
  assert.equal(port.getSurfaceHeight(4, 5), 18);
  assert.deepEqual(port.getCollisionSurface(4.2, 5.4), { x: 4, z: 5, blockY: 18, y: 18.9375, blockId: 19 });
  assert.deepEqual(calls.find(call => call[0] === 'getCollisionSurface'), ['getCollisionSurface', 4.2, 5.4, Infinity]);
  assert.equal(port.loadAround(0, 0, 1), 9);
  assert.equal(port.updateStreaming(2, 3, 2), 2);
  assert.deepEqual(port.pickBlock({ origin: { x: 0, y: 1, z: 0 }, direction: { x: 0, y: 0, z: -1 }, maxDistance: 4.5 }), { x: 1, y: 2, z: 3, id: 7, normal: { x: 0, y: 1, z: 0 }, point: { x: 1.5, y: 3, z: 3.5 }, distance: 2 });
  assert.deepEqual(port.serializeEdits(), [['1,2,3', 7]]);
  port.restoreEdits([['3,2,1', 4]]);
  port.dispose();
  assert.equal(calls.length, 11);
  assert.equal(validateWorldPort(port).valid, true);
});

test('legacy adapter refuses incomplete engine implementations early', () => {
  assert.throws(() => createLegacyWorldPort({ getBlock() {} }), /missing methods/);
  assert.throws(() => createLegacyWorldPort({
    seed: 1,
    getBlock() {}, setBlock() {}, breakBlock() {}, getCollisionSurface() { return null; }, loadAround() {}, updateStreaming() {},
    pickBlock() {}, serializeEdits() {}, restoreEdits() {}, dispose() {},
  }), /generator.heightAt/);
});


test('BlockHit validator accepts a normalized face hit and rejects malformed engine output', () => {
  const hit = { x: -1, y: 12, z: 4, id: 9, normal: { x: -1, y: 0, z: 0 }, point: { x: -1, y: 12.5, z: 4.5 }, distance: 4.4 };
  assert.equal(validateBlockHit(hit, 4.5).valid, true);
  assert.equal(validateBlockHit(null, 4.5).valid, true);
  assert.equal(validateBlockHit({ ...hit, x: -1.2 }, 4.5).valid, false);
  assert.equal(validateBlockHit({ ...hit, normal: { x: 1, y: 1, z: 0 } }, 4.5).valid, false);
  assert.equal(validateBlockHit({ ...hit, distance: 5 }, 4.5).valid, false);
});

test('world port rejects fractional block cells before forwarding them', () => {
  const fakeWorld = {
    seed: 1,
    getBlock() {}, setBlock() {}, breakBlock() {}, pickBlock() {}, getCollisionSurface() { return null; },
    generator: { heightAt: () => 1 }, loadAround() {}, updateStreaming() {},
    serializeEdits() { return []; }, restoreEdits() {}, dispose() {},
  };
  const port = createLegacyWorldPort(fakeWorld);
  assert.throws(() => port.getBlock(1.1, 2, 3), /safe integer/);
  assert.throws(() => port.setBlock(1, 2, 3, 256), /uint8/);
});


test('MAATI block IDs map bijectively to opaque engine IDs and survive serialization', () => {
  const map = createVoxelIdMap([
    { maatiId: 0, engineId: 'air' },
    { maatiId: 1, engineId: 'maati:grass' },
    { maatiId: 2, engineId: 42 },
  ]);
  assert.equal(map.registryVersion, MAATI_BLOCK_REGISTRY_VERSION);
  assert.equal(map.toEngine(1), 'maati:grass');
  assert.equal(map.toEngine(2), 42);
  assert.equal(map.toMaati('air'), 0);
  assert.deepEqual(validateSerializedVoxelIdMap(map.serialize()), { valid: true, errors: [] });
  assert.throws(() => map.toEngine(99), /unknown MAATI block ID/);
  assert.throws(() => map.toMaati('missing'), /unknown engine voxel ID/);
});

test('block ID mapping rejects collisions and missing explicit air mapping', () => {
  assert.throws(() => createVoxelIdMap([{ maatiId: 1, engineId: 'grass' }]), /air block/);
  assert.throws(() => createVoxelIdMap([
    { maatiId: 0, engineId: 'air' },
    { maatiId: 1, engineId: 'same' },
    { maatiId: 2, engineId: 'same' },
  ]), /duplicate engine voxel ID/);
  assert.throws(() => createVoxelIdMap([
    { maatiId: 0, engineId: 'air' },
    { maatiId: 1, engineId: 'grass' },
    { maatiId: 1, engineId: 'stone' },
  ]), /duplicate MAATI block ID/);
});


test('legacy adapter rejects a malformed BlockHit from an engine implementation', () => {
  const fakeWorld = {
    seed: 1,
    generator: { heightAt: () => 1 },
    getBlock() {}, setBlock() {}, breakBlock() {}, getCollisionSurface() { return null; }, loadAround() {}, updateStreaming() {},
    pickBlock: () => ({ x: 0, y: 0, z: 0, id: 999, normal: { x: 0, y: 0, z: 0 }, point: { x: 0, y: 0, z: 0 }, distance: 9 }),
    serializeEdits() { return []; }, restoreEdits() {}, dispose() {},
  };
  const port = createLegacyWorldPort(fakeWorld);
  assert.throws(() => port.pickBlock({
    origin: { x: 0, y: 0, z: 0 }, direction: { x: 0, y: 0, z: -1 }, maxDistance: 4.5,
  }), /invalid BlockHit/);
});

test('legacy streaming accepts zero mesh work while continuing the generation contract', () => {
  const fakeWorld = {
    seed: 1,
    generator: { heightAt: () => 1 },
    getBlock() {}, setBlock() {}, breakBlock() {}, getCollisionSurface() { return null; }, pickBlock() {},
    loadAround() {}, updateStreaming: (x, z, budget) => budget, serializeEdits() { return []; },
    restoreEdits() {}, dispose() {},
  };
  const port = createLegacyWorldPort(fakeWorld);
  assert.equal(port.updateStreaming(0, 0, 0), 0);
  assert.throws(() => port.updateStreaming(0, 0, -1), /non-negative finite number of milliseconds/);
  assert.equal(port.updateStreaming(0, 0, 0.5), 0.5);
  assert.throws(() => port.updateStreaming(0, 0, Number.NaN), /non-negative finite number of milliseconds/);
});


test('collision surface validator enforces exact column and in-block surface coordinates', () => {
  const valid = { x: -2, z: 5, blockY: 12, y: 12 + 15 / 16, blockId: 19 };
  assert.equal(validateCollisionSurface(valid, -1.2, 5.9).valid, true);
  assert.equal(validateCollisionSurface(null, 0, 0).valid, true);
  assert.equal(validateCollisionSurface(null, Infinity, 0).valid, false);
  assert.equal(validateCollisionSurface(null, 0, 0, Number.NaN).valid, false);
  assert.equal(validateCollisionSurface({ ...valid, x: -1 }, -1.2, 5.9).valid, false);
  assert.equal(validateCollisionSurface({ ...valid, y: 14 }, -1.2, 5.9).valid, false);
  assert.equal(validateCollisionSurface({ ...valid, blockId: 0 }, -1.2, 5.9).valid, false);
  assert.equal(validateCollisionSurface(valid, -1.2, 5.9, 12.9).valid, false);
  assert.equal(validateCollisionSurface(valid, -1.2, 5.9, 12.94).valid, true);
});

test('legacy adapter rejects stale or misaligned collision-surface responses', () => {
  const fakeWorld = {
    seed: 2, generator: { heightAt: () => 10 },
    getBlock() {}, setBlock() {}, breakBlock() {}, getCollisionSurface: () => ({ x: 99, z: 2, blockY: 10, y: 11, blockId: 1 }),
    loadAround() {}, updateStreaming() {}, pickBlock() {}, serializeEdits() { return []; }, restoreEdits() {}, dispose() {},
  };
  const port = createLegacyWorldPort(fakeWorld);
  assert.throws(() => port.getCollisionSurface(2.5, 2.5), /invalid collision surface/);
});