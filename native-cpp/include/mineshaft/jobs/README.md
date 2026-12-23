# Jobs module contract

`WorkStealingPool` owns `max(1, hardware_concurrency()-2)` `std::jthread` workers with stop tokens. `BoundedQueue<T>` carries jobs/commands and reports full state rather than allocating without limit. Job descriptors contain stable ID, priority, cancellation token, input revision and completion callback. Chunk generation, meshing, pathfinding and region compression are incremental jobs; simulation never blocks waiting for a full job result.
