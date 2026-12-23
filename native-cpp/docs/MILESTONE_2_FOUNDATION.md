# Milestone 2 — CPU-side render foundation

**Scope in this commit:** robust camera-relative origin management and a persistent-mapped upload ring contract. This is not a Vulkan device/backend implementation.

## 1. Camera-relative world origin

Module: `mineshaft::core::WorldOriginRebaser`.

- Authoritative camera/world coordinates remain `Vec3d` (`double x/y/z`). The maximum accepted absolute coordinate is `2^53 - 513` blocks; larger values are rejected because a double cannot distinguish every integer block there.
- The render-origin lattice spacing is exactly 256 blocks per axis.
- New lattice coordinate is `round(camera_axis / 256) * 256`, with C++ `std::round` tie-away-from-zero semantics.
- Rebase threshold is strict: `max(abs(camera_axis - origin_axis)) > 192.0` blocks. A snapped origin leaves no more than 128 blocks local displacement on any axis.
- `origin_blocks()` exposes signed 64-bit lattice coordinates. `origin_world()` converts those exact integer multiples to double.
- `OriginUpdate::origin_delta = new_origin - old_origin`. Existing render-relative transforms must subtract this value. Physics, DDA, saves, network packets, deterministic replay and ECS coordinates are never rebased.
- `to_render_relative()` subtracts origin in double precision, rejects non-finite or non-float-representable results, then casts each component to `float`.

No world/chunk/player API is changed by origin rebasing; the renderer owns this conversion boundary.

## 2. Persistent-mapped staging ring

Module: `mineshaft::render::StagingRing`.

### Ownership and concurrency

- `StagingRing` accepts `std::span<std::byte>` over externally owned mapped memory. In production this span is supplied by a VMA allocation and remains valid for the ring's lifetime.
- It owns no Vulkan object and does not map, flush, invalidate, submit, wait, or issue barriers.
- Exactly one render thread calls `reserve`, `view`, `commit` and `retire`. No mutex/atomic is included. GPU completion is sampled by the render thread and passed as a monotonic completed timeline value.
- The fixed metadata queue has 512 records. No heap allocation occurs in reserve/commit/retire.

### Reservation rules

- `bytes` must be in `[1, capacity]`.
- `alignment` must be a non-zero power of two. Alignment is applied to the actual mapped address (`base_address + offset`), not only to the ring-relative offset.
- Every returned slice is physically contiguous. If an allocation would cross the physical end, the candidate advances to the next ring cycle and is realigned.
- `StagingSlice` is `(uint64 sequence, size_t offset, size_t size)`. Sequence tokens distinguish stale/reused offsets.
- `view(slice)` succeeds only while the matching reservation remains uncommitted and returns exactly `size` bytes. The caller must stop using every previously obtained span before `commit`; C++ cannot revoke an already copied `std::span`.
- An unsubmitted reservation may be cancelled only in LIFO order. `cancel(slice)` accepts the newest uncommitted reservation, restores its saved absolute head cursor and invalidates its sequence token. This prevents an abandoned reservation from permanently blocking FIFO retirement.

### GPU lifetime

- `commit(slice, retire_value)` may happen once per slice. `retire_value` must be greater than or equal to the previous committed timeline value. Production submits transfer work in allocation order on the ring's timeline semaphore.
- `retire(completed)` reclaims only the committed FIFO prefix with `retire_value <= completed`. An uncommitted head record blocks later records from reclamation; this is intentional and makes the reservation/submit contract explicit.
- When no records remain, absolute cursors reset to zero. This recovers alignment padding after a complete cycle without changing any live slice.
- Non-coherent mapped memory flushes must align start/end to `VkPhysicalDeviceLimits::nonCoherentAtomSize`. The Vulkan adapter owns that calculation. Transfer write visibility to vertex/index/indirect/compute consumers uses explicit Synchronization2 barriers.

### Error cases

`InvalidBackingMemory`, `InvalidSize`, `InvalidAlignment`, `OutOfSpace`, `RecordQueueFull`, `InvalidOrStaleSlice`, and `TimelineValueOutOfOrder` are returned without exceptions.

## 3. Test coverage

The dependency-free offline test runner and Catch2 suite cover:

1. 192-block rebase hysteresis.
2. 256-block nearest-grid snapping and origin delta.
3. Positive and negative world coordinates.
4. 10,001-block camera position precision preservation.
5. Non-finite and beyond-exact-double input rejection.
6. Actual mapped-pointer alignment and bounded slice views.
7. GPU-live region protection before timeline completion.
8. Physical-end wrap without a split slice.
9. Monotonic timeline commits and FIFO retirement.
10. Zero-size / invalid-alignment rejection.
11. Stale/double commit rejection.
12. Fixed 512-record metadata capacity.
13. Full-capacity allocation after an empty ring cycle.
14. LIFO cancellation of unsubmitted reservations and rejection of non-tail cancellation.
15. CPU write-view closes on commit and reopens only after a new reservation.

## 4. Exit gates for the remaining Vulkan shell

- GLFW 3.4 creates a window and Vulkan surface.
- Enumerate Vulkan 1.3 physical devices and query queue families, dynamic rendering, Synchronization2, timeline semaphores, descriptor indexing, draw-indirect-count and multi-draw-indirect capabilities.
- Require Vulkan 1.3 + dynamic rendering + Synchronization2 + timeline semaphore; optional features use explicit fallbacks.
- VMA allocates device-local and host-visible buffers. Validate memory budgets and `nonCoherentAtomSize` flush/invalidate ranges.
- Swapchain resize, acquire/present out-of-date, suboptimal, surface lost and device lost are explicit state transitions.
- One empty frame renders cleanly with validation layers and zero descriptor/pipeline lifetime errors on two vendor drivers.

The current development container has no Vulkan SDK headers/libraries and no exposed GPU, so these hardware gates cannot be claimed as complete here.
