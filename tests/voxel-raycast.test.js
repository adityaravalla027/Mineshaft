import test from 'node:test';
import assert from 'node:assert/strict';
import { raycastVoxels } from '../src/engine/voxel-raycast.js';

const key = (x, y, z) => `${x},${y},${z}`;
const worldFrom = entries => {
  const blocks = new Map(entries);
  return (x, y, z) => blocks.get(key(x, y, z)) ?? 0;
};
const cast = (world, origin, direction, maxDistance = 8, isTargetable = id => id > 0) =>
  raycastVoxels({ origin, direction, maxDistance, getBlock: world, isTargetable });

test('DDA returns the first positive-X voxel, entered face, point and distance', () => {
  const hit = cast(worldFrom([[key(2, 0, 0), 3]]), { x: 0.5, y: 0.5, z: 0.5 }, { x: 4, y: 0, z: 0 });
  assert.deepEqual({ x: hit.x, y: hit.y, z: hit.z, id: hit.id }, { x: 2, y: 0, z: 0, id: 3 });
  assert.deepEqual(hit.normal, { x: -1, y: 0, z: 0 });
  assert.deepEqual(hit.point, { x: 2, y: 0.5, z: 0.5 });
  assert.equal(hit.distance, 1.5);
});

test('DDA returns the positive-X face when traversing in the negative direction', () => {
  const hit = cast(worldFrom([[key(1, 0, 0), 4]]), { x: 3.5, y: 0.5, z: 0.5 }, { x: -1, y: 0, z: 0 });
  assert.equal(hit.x, 1);
  assert.deepEqual(hit.normal, { x: 1, y: 0, z: 0 });
  assert.equal(hit.distance, 1.5);
});

test('exact negative-direction grid boundary starts in the cell being entered', () => {
  const hit = cast(worldFrom([[key(0, 0, 0), 5], [key(1, 0, 0), 6]]), { x: 1, y: 0.5, z: 0.5 }, { x: -1, y: 0, z: 0 });
  assert.equal(hit.x, 0);
  assert.equal(hit.id, 5);
  assert.equal(hit.distance, 0);
});

test('maximum reach is inclusive at the entered voxel boundary', () => {
  const world = worldFrom([[key(5, 0, 0), 7]]);
  assert.equal(cast(world, { x: 0.5, y: 0.5, z: 0.5 }, { x: 1, y: 0, z: 0 }, 4.5)?.x, 5);
  assert.equal(cast(world, { x: 0.5, y: 0.5, z: 0.5 }, { x: 1, y: 0, z: 0 }, 4.499), null);
});

test('non-targetable fluids are traversed until a targetable block is found', () => {
  const world = worldFrom([[key(1, 0, 0), 8], [key(2, 0, 0), 3]]);
  const hit = cast(world, { x: 0.5, y: 0.5, z: 0.5 }, { x: 1, y: 0, z: 0 }, 4.5, id => id !== 8 && id > 0);
  assert.equal(hit.x, 2);
  assert.equal(hit.id, 3);
});

test('origin inside a targetable block reports a zero-distance hit with deterministic face normal', () => {
  const hit = cast(worldFrom([[key(-2, 4, 1), 9]]), { x: -1.5, y: 4.5, z: 1.5 }, { x: 0.2, y: -0.9, z: 0.1 });
  assert.equal(hit.distance, 0);
  assert.deepEqual(hit.normal, { x: 0, y: 1, z: 0 });
});

test('exact diagonal corner ties advance all tied axes and use deterministic X face priority', () => {
  const world = worldFrom([[key(1, 0, 0), 2], [key(1, 1, 0), 3]]);
  const hit = cast(world, { x: 0.5, y: 0.5, z: 0.5 }, { x: 1, y: 1, z: 0 });
  assert.deepEqual({ x: hit.x, y: hit.y, z: hit.z, id: hit.id }, { x: 1, y: 1, z: 0, id: 3 });
  assert.deepEqual(hit.normal, { x: -1, y: 0, z: 0 });
});

test('voxel raycast rejects invalid vectors, distance, callbacks and zero direction', () => {
  const world = worldFrom([]);
  const input = { origin: { x: 0, y: 0, z: 0 }, direction: { x: 1, y: 0, z: 0 }, maxDistance: 4, getBlock: world };
  assert.throws(() => raycastVoxels({ ...input, origin: { x: NaN, y: 0, z: 0 } }), /finite/);
  assert.throws(() => raycastVoxels({ ...input, maxDistance: Infinity }), /non-negative finite/);
  assert.throws(() => raycastVoxels({ ...input, getBlock: null }), /getBlock/);
  assert.throws(() => raycastVoxels({ ...input, isTargetable: null }), /isTargetable/);
  assert.throws(() => raycastVoxels({ ...input, direction: { x: 0, y: 0, z: 0 } }), /finite non-zero magnitude/);
  assert.throws(() => raycastVoxels({ ...input, direction: { x: 1.7e308, y: 1.7e308, z: 0 } }), /finite non-zero magnitude/);
});


test('a very small but non-zero direction vector is normalized rather than rejected', () => {
  const hit = cast(worldFrom([[key(1, 0, 0), 2]]), { x: 0.5, y: 0.5, z: 0.5 }, { x: 1e-300, y: 0, z: 0 });
  assert.equal(hit?.x, 1);
  assert.equal(hit?.distance, 0.5);
});


test('selection AABBs prevent hits through empty parts of a partial block', () => {
  const farmland = [{ minX: 0, minY: 0, minZ: 0, maxX: 1, maxY: 15 / 16, maxZ: 1 }];
  const world = worldFrom([[key(1, 0, 0), 19]]);
  const query = {
    origin: { x: 0.5, y: 0.97, z: 0.5 }, direction: { x: 1, y: 0, z: 0 },
    maxDistance: 4.5, getBlock: world, getSelectionShapes: () => farmland,
  };
  assert.equal(raycastVoxels(query), null, 'ray above farmland must pass through its unoccupied top layer');
  assert.equal(raycastVoxels({ ...query, origin: { x: 0.5, y: 0.9, z: 0.5 } })?.x, 1);
});

test('selection AABBs make narrow plants selectable only through their actual box', () => {
  const torch = [{ minX: 0.4, minY: 0, minZ: 0.4, maxX: 0.6, maxY: 0.6, maxZ: 0.6 }];
  const world = worldFrom([[key(1, 0, 0), 22]]);
  const query = {
    origin: { x: 0.5, y: 0.3, z: 0.1 }, direction: { x: 1, y: 0, z: 0 },
    maxDistance: 4.5, getBlock: world, getSelectionShapes: () => torch,
  };
  assert.equal(raycastVoxels(query), null, 'ray beside narrow torch must miss');
  assert.equal(raycastVoxels({ ...query, origin: { x: 0.5, y: 0.3, z: 0.5 } })?.id, 22);
});

test('DDA rejects origins or traversals outside safe integer block coordinates', () => {
  const world = worldFrom([]);
  assert.throws(() => raycastVoxels({ origin: { x: Number.MAX_SAFE_INTEGER + 2, y: 0, z: 0 }, direction: { x: 1, y: 0, z: 0 }, maxDistance: 4, getBlock: world }), /safe integer/);
  assert.throws(() => raycastVoxels({ origin: { x: Number.MAX_SAFE_INTEGER, y: 0, z: 0 }, direction: { x: 1, y: 0, z: 0 }, maxDistance: 4, getBlock: world }), /safe integer/);
});

test('DDA first-hit results agree with brute-force ray/AABB intersections over seeded sparse worlds', () => {
  let state = 0x5eed1234;
  const random = () => {
    state ^= state << 13;
    state ^= state >>> 17;
    state ^= state << 5;
    return (state >>> 0) / 4294967296;
  };

  for (let sample = 0; sample < 240; sample++) {
    const blocks = new Map();
    for (let x = -3; x <= 3; x++) {
      for (let y = -3; y <= 3; y++) {
        for (let z = -3; z <= 3; z++) {
          if (random() < 0.07) blocks.set(key(x, y, z), 1 + Math.floor(random() * 200));
        }
      }
    }

    const origin = { x: random() * 2 - 1, y: random() * 2 - 1, z: random() * 2 - 1 };
    let direction = { x: random() * 2 - 1, y: random() * 2 - 1, z: random() * 2 - 1 };
    if (Math.hypot(direction.x, direction.y, direction.z) < 1e-8) direction = { x: 1, y: 0, z: 0 };
    const maxDistance = 4.5;
    const getBlock = worldFrom(blocks);
    const actual = raycastVoxels({ origin, direction, maxDistance, getBlock });

    const magnitude = Math.hypot(direction.x, direction.y, direction.z);
    const unit = { x: direction.x / magnitude, y: direction.y / magnitude, z: direction.z / magnitude };
    let expected = null;
    for (const [cellKey, id] of blocks) {
      const [x, y, z] = cellKey.split(',').map(Number);
      let near = -Infinity;
      let far = Infinity;
      let misses = false;
      for (const [o, d, min, max] of [
        [origin.x, unit.x, x, x + 1],
        [origin.y, unit.y, y, y + 1],
        [origin.z, unit.z, z, z + 1],
      ]) {
        if (d === 0) {
          if (o < min || o > max) misses = true;
          continue;
        }
        near = Math.max(near, Math.min((min - o) / d, (max - o) / d));
        far = Math.min(far, Math.max((min - o) / d, (max - o) / d));
      }
      if (misses || near > far || far < 0) continue;
      const distance = Math.max(0, near);
      if (distance <= maxDistance && (!expected || distance < expected.distance)) {
        expected = { x, y, z, id, distance };
      }
    }

    assert.equal(actual === null, expected === null, `ray sample ${sample} hit/miss mismatch`);
    if (actual && expected) {
      assert.deepEqual({ x: actual.x, y: actual.y, z: actual.z, id: actual.id }, {
        x: expected.x, y: expected.y, z: expected.z, id: expected.id,
      }, `ray sample ${sample} target mismatch`);
      assert.ok(Math.abs(actual.distance - expected.distance) < 1e-7, `ray sample ${sample} distance mismatch`);
    }
  }
});