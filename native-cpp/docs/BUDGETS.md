# Mineshaft Native — Frame-Time and Memory Budgets

These are engineering budgets and acceptance thresholds, not measured benchmark results. Target hardware for the first profile: 8-core desktop CPU, 16 GiB RAM, Vulkan 1.3 GPU with 8 GiB VRAM. Render distance means a radius of 16 chunk columns; a square streaming window has up to 33×33 = 1,089 columns, subject to vertical/visibility pruning.

## Frame budget at 60 FPS

Hard wall-clock target: 16.67 ms. CPU and GPU execute concurrently; each column below is a separate CPU or GPU budget and should not be added as one serial sum.

| Stage | CPU budget | GPU budget | Acceptance rule |
|---|---:|---:|---|
| Input, camera and command collection | 0.45 ms | — | No blocking input wait after events are polled |
| Frustum/Hi-Z culling and draw-list construction | 0.85 ms | 0.35 ms | Culling dispatch ≤0.35 ms; skip stale Hi-Z for new geometry |
| Vulkan command recording/submission | 1.20 ms | — | No per-chunk descriptor allocation; batch by pipeline/material |
| Opaque world pass | — | 3.80 ms | Front-to-back; depth prepass only when profiling shows benefit |
| Alpha-test cutout pass | — | 1.20 ms | Shared atlas and alpha threshold; avoid excessive overdraw |
| Translucent pass | — | 1.60 ms | Back-to-front; explicit transparent budget |
| Sky, fog, clouds and point lights | — | 1.10 ms | Volumetric steps capped and quality scalable |
| UI and debug overlay | 0.45 ms | 0.70 ms | HUD batched; detailed graph disabled unless F3 open |
| Audio mixing/command submission | 0.20 ms | — | Callback deadline independent of render frame |
| Chunk upload/staging scheduling | 0.50 ms | 0.50 ms | ≤8 MiB upload budget/frame; ring never overwritten before fence |
| CPU frame bookkeeping | 0.60 ms | — | Frame arena reset only after work completion |
| **Budgeted CPU total** | **4.25 ms** | | CPU target leaves ≥12.42 ms margin for operating system, jobs and spikes |
| **Budgeted GPU total** | | **8.90 ms** | Leaves ≥7.77 ms GPU headroom at 60 FPS |

Frame acceptance: p95 CPU frame ≤8.0 ms, p95 GPU frame ≤12.0 ms, p99 presented frame ≤16.67 ms at target settings. Average FPS alone is insufficient. Dynamic resolution or draw-distance reduction is allowed only after recording the original bottleneck metric.

## Simulation budget at 20 TPS

Hard tick deadline: 50.00 ms. Work is deterministic and ordered. Heavy generation, meshing, region compression and pathfinding are incremental jobs and do not execute to completion inside one tick.

| Simulation subsystem | Budget per tick | Work cap / rule |
|---|---:|---|
| Input and network command validation | 2.0 ms | Bounded packet count and command queue; reject oversized frames |
| Player movement and swept AABB | 4.0 ms | Player + local vehicles; broadphase candidates bounded |
| Entity systems, AI and navigation | 8.0 ms | Path solve ≤one per agent every 5 ticks; stagger agents |
| Scheduled blocks, fluids and signals | 8.0 ms | Deterministic event heap; 4,096 logic events/chunk/tick cap |
| Lighting propagation | 7.0 ms | Incremental BFS queue; preserve unfinished queue state |
| Random ticks and crop/leaf updates | 3.0 ms | Three random samples per eligible sub-chunk per tick |
| Weather, time, status effects and inventory | 2.0 ms | Fixed deterministic system order |
| Replication snapshot and packet encoding | 3.0 ms | Dirty-state deltas; chunk payloads asynchronous |
| Save snapshot enqueue and dirty tracking | 1.0 ms | No disk write or compression in tick thread |
| **Budgeted total** | **38.0 ms** | **12.0 ms reserve** for spikes and scheduler overhead |

Tick acceptance: p95 tick ≤40 ms, p99 ≤50 ms, no persistent backlog growth, no unbounded catch-up. The server records tick overruns and throttles low-priority random ticks, AI path refresh and lighting work before it drops authoritative simulation steps.

## Host memory budget at 16-chunk radius

| Allocation group | Budget |
|---|---:|
| Resident block states, 24 sub-chunks/column, palettes and handles | 256 MiB |
| CPU mesh cache and immutable neighbour snapshots | 192 MiB |
| Generation, climate, structures, biome and terrain caches | 96 MiB |
| Lighting cells and BFS queues | 64 MiB |
| Entity ECS, navigation and spatial hash | 64 MiB |
| Job scratch arenas and worker queues | 96 MiB |
| Network send/receive and prediction history | 32 MiB |
| Audio buffers and voice state | 32 MiB |
| UI, registries and asset metadata | 64 MiB |
| Triple frame arenas and CPU transient | 24 MiB |
| Save/decode arenas and region cache | 64 MiB |
| Runtime baseline, allocator overhead and safety margin | 128 MiB |
| **Target resident host memory** | **1,112 MiB** |

Sub-chunk reference sizes: 64 B uniform; 2,176 B 4-bit palette; 4,672 B 8-bit palette; 8,256 B direct 16-bit. The 256 MiB world-state budget is a hard residency gate. When exceeded, unload farthest non-persistent columns, then release unused terrain/lighting caches; never silently evict unsaved edits.

## GPU memory budget

| Resource | Target |
|---|---:|
| Resident opaque/cutout/translucent meshes at radius 16 | 384 MiB |
| Texture arrays, mip chains, material lookup | 256 MiB |
| Shadows, depth, Hi-Z and render targets | 160 MiB |
| Persistent mapped staging ring | 64 MiB |
| Compute culling buffers and indirect commands | 32 MiB |
| UI and post-process targets | 32 MiB |
| **Target GPU resident allocation** | **928 MiB** |

A device with less than 2 GiB available for the process uses smaller render distance/texture residency. Mesh LOD and atlas streaming are quality tiers; memory pressure must not corrupt or partially publish geometry.
