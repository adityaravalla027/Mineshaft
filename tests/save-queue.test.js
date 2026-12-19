import test from 'node:test';
import assert from 'node:assert/strict';
import { LatestSaveQueue } from '../src/persistence/save-queue.js';

function deferred() {
  let resolve;
  const promise = new Promise(r => { resolve = r; });
  return { promise, resolve };
}

test('save queue serializes writes and never lets an older snapshot finish last', async () => {
  const first = deferred();
  const writes = [];
  const queue = new LatestSaveQueue(async snapshot => {
    writes.push(snapshot.revision);
    if (writes.length === 1) await first.promise;
    return true;
  });
  const a = queue.request({ revision: 1 });
  const b = queue.request({ revision: 2 });
  const c = queue.request({ revision: 3 });
  first.resolve();
  assert.equal(await a, true);
  assert.equal(await b, true);
  assert.equal(await c, true);
  assert.deepEqual(writes, [1, 3]);
  assert.equal(queue.committedRevision, 3);
});

test('save queue clones snapshots before asynchronous writes', async () => {
  const gate = deferred();
  let written;
  const queue = new LatestSaveQueue(async snapshot => { await gate.promise; written = snapshot; return true; });
  const mutable = { player: { x: 1 }, edits: [[1, 2]] };
  const result = queue.request(mutable);
  mutable.player.x = 99;
  mutable.edits[0][1] = 88;
  gate.resolve();
  assert.equal(await result, true);
  assert.deepEqual(written, { player: { x: 1 }, edits: [[1, 2]] });
});

test('newest pending snapshot coalesces intermediate snapshots', async () => {
  const gate = deferred();
  const writes = [];
  const queue = new LatestSaveQueue(async snapshot => {
    writes.push(snapshot.revision);
    if (writes.length === 1) await gate.promise;
    return true;
  });
  const results = [queue.request({ revision: 1 }), queue.request({ revision: 2 }), queue.request({ revision: 3 }), queue.request({ revision: 4 })];
  gate.resolve();
  assert.deepEqual(await Promise.all(results), [true, true, true, true]);
  assert.deepEqual(writes, [1, 4]);
});

test('failed latest write is reported and flush resolves false', async () => {
  const queue = new LatestSaveQueue(async () => false);
  assert.equal(await queue.request({ revision: 1 }), false);
  assert.equal(await queue.flush(), false);
});

test('writer exceptions do not strand pending save callers', async () => {
  const queue = new LatestSaveQueue(async () => { throw new Error('disk unavailable'); });
  assert.equal(await queue.request({ revision: 1 }), false);
  assert.equal(await queue.flush(), false);
});

test('queue rejects a missing writer and non-cloneable snapshots', () => {
  assert.throws(() => new LatestSaveQueue(null), /writer/);
  const queue = new LatestSaveQueue(async () => true);
  assert.throws(() => queue.request({ fn() {} }), /clone|serializ/i);
});

test('a failed older snapshot is superseded by a successful newer snapshot', async () => {
  const gate = deferred();
  let calls = 0;
  const queue = new LatestSaveQueue(async () => {
    calls += 1;
    if (calls === 1) { await gate.promise; return false; }
    return true;
  });
  const oldRequest = queue.request({ revision: 1 });
  const newRequest = queue.request({ revision: 2 });
  gate.resolve();
  assert.equal(await oldRequest, true);
  assert.equal(await newRequest, true);
  assert.equal(queue.committedRevision, 2);
  assert.equal(await queue.flush(), true);
});

test('save queue never runs two storage writers concurrently', async () => {
  let active = 0;
  let maxActive = 0;
  const gates = [];
  const queue = new LatestSaveQueue(async () => {
    active += 1;
    maxActive = Math.max(maxActive, active);
    const gate = deferred();
    gates.push(gate);
    await gate.promise;
    active -= 1;
    return true;
  });
  const a = queue.request({ n: 1 });
  const b = queue.request({ n: 2 });
  await new Promise(resolve => setImmediate(resolve));
  assert.equal(maxActive, 1);
  gates[0].resolve();
  await new Promise(resolve => setImmediate(resolve));
  gates[1].resolve();
  assert.deepEqual(await Promise.all([a, b]), [true, true]);
  assert.equal(maxActive, 1);
});