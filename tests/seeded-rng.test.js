import test from 'node:test';
import assert from 'node:assert/strict';
import { createSeededRandom } from '../src/engine/seeded-rng.js';

test('seeded random streams reproduce the same sequence for the same seed', () => {
  const a = createSeededRandom(123456);
  const b = createSeededRandom(123456);
  assert.deepEqual(Array.from({ length: 32 }, () => a()), Array.from({ length: 32 }, () => b()));
});

test('different seeds produce different random streams', () => {
  const a = createSeededRandom(123456);
  const b = createSeededRandom(123457);
  assert.notDeepEqual(Array.from({ length: 8 }, () => a()), Array.from({ length: 8 }, () => b()));
});

test('random output is finite and lies in the half-open unit interval', () => {
  const random = createSeededRandom(0);
  for (let i = 0; i < 1000; i++) {
    const value = random();
    assert.ok(Number.isFinite(value));
    assert.ok(value >= 0 && value < 1);
  }
});

test('zero seed is safely remapped and state can be inspected without advancing', () => {
  const random = createSeededRandom(0);
  const before = random.getState();
  assert.notEqual(before, 0);
  assert.equal(random.getState(), before);
  const next = random.nextUint32();
  assert.notEqual(next, before);
});

test('seed validation rejects non-uint32 values', () => {
  assert.throws(() => createSeededRandom(-1), /unsigned 32-bit/);
  assert.throws(() => createSeededRandom(1.5), /unsigned 32-bit/);
  assert.throws(() => createSeededRandom(0x100000000), /unsigned 32-bit/);
});