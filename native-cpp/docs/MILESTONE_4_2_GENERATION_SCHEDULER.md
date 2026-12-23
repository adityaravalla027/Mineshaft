# Milestone 4.2 — bounded generation worker scheduler

**Project version:** 0.6.0  
**Scope:** bounded CPU callback executor with explicit stage tickets, priority ordering and cooperative cancellation.  
**Not included:** terrain-stage integration, column ownership, immutable result buffers, transactional publication, streaming admission or render scheduling.

## Job identity and admission

`GenerationJobSpec` carries dimension ID, signed 64-bit chunk coordinates, an expected `GenerationTicket`, the exact next output stage, an integer priority and a callback. Submission rejects missing callbacks, zero/out-of-range revisions, invalid stage IDs and skipped stage transitions. A closed scheduler rejects all later submissions with `ShuttingDown`.

The scheduler owns a fixed worker count and a maximum number of queued jobs. Running callbacks do not consume pending queue slots. Lower numeric priorities dispatch first; equal priorities preserve FIFO submission order through monotonically increasing job IDs. Job IDs are never reused.

## State and cancellation

Job states are `Queued → Running → Completed | Cancelled | Failed`. Each worker callback receives an immutable context with job ID, dimension/chunk identity, expected ticket, output stage and a job-local `std::stop_token`.

- Cancel by ID removes a queued job immediately or requests cooperative stop for a running job.
- Stale-revision cancellation is scoped to exact `(dimension, chunk, revision)` identity and is idempotent.
- Exceptions are caught and retained as `Failed` state with an inspectable message.
- Terminal records remain queryable until `forget()`; the caller must bound retained metadata.
- `wait()` and `wait_for()` hold a shared job-state reference while sleeping, so a concurrent `forget()` cannot invalidate the wait predicate.
- `shutdown()` rejects new work, marks queued work cancelled, requests stop for running work and joins workers. Call it from a non-worker thread; callbacks must cooperate or shutdown will wait for them to return.

## Ownership contract

The executor does not read or write `ChunkColumn` or `SubChunk` data itself. Callback code must acquire the appropriate world/pool ownership, verify the expected revision immediately before publication, and discard stale results. `SubChunkPool` remains unsynchronized and single-writer. A generic worker queue does not make terrain generation transactional and does not provide work stealing, priority aging, memory admission, result deduplication or a chunk streaming manager.

## Verification

The offline runner exercises invalid configurations, exact next-stage validation, priority/FIFO order, queue capacity, queued/running cancellation, dimension-aware stale-revision matching, callback exception capture, shutdown and terminal record retention. Catch2 coverage is in `tests/test_generation_scheduler_catch2.cpp`.
