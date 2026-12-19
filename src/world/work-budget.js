/**
 * Time-sliced round-robin work runner for incremental world tasks.
 * A single task slice is always permitted so progress cannot starve when the
 * frame begins at or beyond its budget. Tasks must be deterministic and
 * idempotent across calls; scheduling order must not affect generated data.
 */
function defaultClock() {
  return globalThis.performance?.now?.() ?? Date.now();
}

export function runRoundRobinBudget(tasks, {
  budgetMs = 2,
  sliceSize = 4,
  now = defaultClock,
  startAfterKey = null,
} = {}) {
  if (!Array.isArray(tasks)) throw new TypeError('tasks must be an array');
  if (!Number.isFinite(budgetMs) || budgetMs <= 0) throw new RangeError('budgetMs must be positive');
  if (!Number.isSafeInteger(sliceSize) || sliceSize < 1) throw new RangeError('sliceSize must be a positive integer');
  if (typeof now !== 'function') throw new TypeError('now must be a function');
  const keys = new Set();
  for (const task of tasks) {
    if (!task || typeof task.step !== 'function') throw new TypeError('each task must have a step() function');
    if (typeof task.key !== 'string' || !task.key) throw new TypeError('each task must have a non-empty key');
    if (keys.has(task.key)) throw new Error(`duplicate work task key: ${task.key}`);
    keys.add(task.key);
  }

  const pending = [...tasks];
  const completed = [];
  let previousTime = -Infinity;
  const readTime = () => {
    const value = now();
    if (!Number.isFinite(value)) throw new TypeError('clock must return a finite number');
    if (value < previousTime) throw new RangeError('clock must be monotonic');
    previousTime = value;
    return value;
  };
  const startedAt = readTime();
  const priorIndex = startAfterKey === null ? -1 : pending.findIndex(task => task.key === startAfterKey);
  let cursor = priorIndex >= 0 ? (priorIndex + 1) % Math.max(1, pending.length) : 0;
  let slices = 0;
  let lastTaskKey = null;

  while (pending.length && (slices === 0 || readTime() - startedAt < budgetMs)) {
    const task = pending[cursor];
    const done = task.step(sliceSize) === true;
    slices++;
    lastTaskKey = task.key;
    if (done) {
      completed.push(task);
      pending.splice(cursor, 1);
      if (cursor >= pending.length) cursor = 0;
    } else {
      cursor = (cursor + 1) % pending.length;
    }
  }

  return Object.freeze({ pending, completed, slices, lastTaskKey });
}