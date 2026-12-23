# Memory module contract

`FrameArena` is a per-frame 64-byte aligned monotonic allocator reset after CPU command recording; use three frame slots. `JobArena` is worker-local and cannot leak pointers beyond a job fence. `SubChunkPool` allocates the 0/4/8/16-bit voxel payload size classes at 64-byte alignment. `StagingRing` is persistently mapped VMA memory whose allocations are retired by Vulkan timeline semaphore values. Owning raw `new`/`delete` is forbidden.
