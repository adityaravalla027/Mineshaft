/**
 * Serializes asynchronous world saves and coalesces pending snapshots.
 *
 * IndexedDB transactions are asynchronous. Without a single writer, an older
 * snapshot can be queued behind a newer gameplay state and overwrite it. This
 * queue permits one write at a time and keeps only the newest not-yet-started
 * snapshot. Every caller is settled when its revision or a newer revision has
 * been durably accepted by the configured writer.
 */
function cloneSnapshot(value) {
  if (typeof structuredClone === 'function') return structuredClone(value);
  return JSON.parse(JSON.stringify(value));
}

export class LatestSaveQueue {
  constructor(writer) {
    if (typeof writer !== 'function') throw new TypeError('save queue requires an async writer');
    this.writer = writer;
    this.nextRevision = 0;
    this.committedRevision = 0;
    this.pending = null;
    this.running = false;
    this.lastResult = true;
    this.waiters = [];
    this.idleWaiters = [];
  }

  request(snapshot) {
    const revision = ++this.nextRevision;
    const copy = cloneSnapshot(snapshot);
    this.pending = { revision, snapshot: copy };
    const result = new Promise(resolve => this.waiters.push({ revision, resolve }));
    this.#drain();
    return result;
  }

  flush() {
    if (!this.running && !this.pending) return Promise.resolve(this.lastResult);
    return new Promise(resolve => this.idleWaiters.push(resolve));
  }

  async #drain() {
    if (this.running) return;
    this.running = true;
    let finalResult = true;
    try {
      while (this.pending) {
        const batch = this.pending;
        this.pending = null;
        let ok = false;
        try {
          ok = (await this.writer(batch.snapshot)) === true;
        } catch {
          ok = false;
        }
        this.lastResult = ok;
        finalResult = ok;
        if (ok) {
          this.committedRevision = Math.max(this.committedRevision, batch.revision);
          this.#settleThrough(batch.revision, true);
        } else if (!this.pending) {
          this.#settleThrough(batch.revision, false);
        } else {
          // A newer snapshot supersedes this failed write; its result will
          // settle all earlier callers once the newest snapshot is attempted.
        }
      }
    } finally {
      this.running = false;
      if (this.pending) {
        // A request may arrive between the final loop check and this finally.
        this.#drain();
        return;
      }
      for (const resolve of this.idleWaiters.splice(0)) resolve(finalResult);
    }
  }

  #settleThrough(revision, result) {
    const remaining = [];
    for (const waiter of this.waiters) {
      if (waiter.revision <= revision) waiter.resolve(result);
      else remaining.push(waiter);
    }
    this.waiters = remaining;
  }
}