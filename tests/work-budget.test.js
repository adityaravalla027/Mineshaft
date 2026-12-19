import test from 'node:test';
import assert from 'node:assert/strict';
import { runRoundRobinBudget } from '../src/world/work-budget.js';

test('round-robin work runner advances all active tasks fairly', () => {
  const order = [];
  const makeTask = (id, count) => {
    let done = 0;
    return { key: id, step(size) { order.push(id); done += size; return done >= count; } };
  };
  const now = () => 0;
  const result = runRoundRobinBudget([makeTask('A', 2), makeTask('B', 2)], {
    budgetMs: 5, sliceSize: 1, now,
  });
  assert.deepEqual(order, ['A', 'B', 'A', 'B']);
  assert.equal(result.completed.length, 2);
  assert.equal(result.pending.length, 0);
  assert.equal(result.slices, 4);
});

test('time budget stops new slices but always allows one slice of progress', () => {
  let reads = 0;
  const now = () => reads++ === 0 ? 0 : 10;
  let steps = 0;
  const result = runRoundRobinBudget([{ key: 'single', step() { steps++; return false; } }], {
    budgetMs: 2, sliceSize: 4, now,
  });
  assert.equal(steps, 1);
  assert.equal(result.slices, 1);
  assert.equal(result.pending.length, 1);
});

test('round-robin work runner validates budgets and task contracts', () => {
  assert.throws(() => runRoundRobinBudget({}, {}), /tasks must be an array/);
  assert.throws(() => runRoundRobinBudget([{ key: 'bad-budget', step() {} }], { budgetMs: 0 }), /budgetMs/);
  assert.throws(() => runRoundRobinBudget([{ key: 'bad-budget', step() {} }], { sliceSize: 0 }), /sliceSize/);
  assert.throws(() => runRoundRobinBudget([{ key: 'missing-step' }]), /step\(\)/);
  assert.throws(() => runRoundRobinBudget([{ key: 'a', step() { return false; } }], { now: () => Number.NaN }), /finite number/);
});


test('scheduler resumes after the last task so a tiny frame budget cannot starve later chunks', () => {
  const order = [];
  const tasks = ['A', 'B', 'C'].map(key => ({ key, step() { order.push(key); return false; } }));
  let cursorKey = null;
  const clock = () => {
    let reads = 0;
    return () => reads++ === 0 ? 0 : 100;
  };
  for (let frame = 0; frame < 3; frame++) {
    const result = runRoundRobinBudget(tasks, { budgetMs: 1, sliceSize: 1, now: clock(), startAfterKey: cursorKey });
    cursorKey = result.lastTaskKey;
  }
  assert.deepEqual(order, ['A', 'B', 'C']);
  assert.throws(() => runRoundRobinBudget([{ key: 'a', step() {} }], { now: (() => { let n = 2; return () => n--; })() }), /monotonic/);
});