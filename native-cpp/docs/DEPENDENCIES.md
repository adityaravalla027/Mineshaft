# Native dependency pins and integration policy

The dependency set is deliberately versioned. Do not track arbitrary `master` branches in production builds.

| Component | Provider | Role | Pin policy |
|---|---|---|---|
| CMake | System/toolchain | Build graph | Minimum 3.28; CI records exact runner version |
| Ninja | System/toolchain | Build executor | Pin CI image; local 1.12+ |
| GLFW | vcpkg `glfw3` | Window/input/surface | Minimum 3.4; lock exact port version in baseline |
| Vulkan SDK / Vulkan-Hpp | Vulkan SDK + vcpkg `vulkan`/headers | Vulkan 1.3 API | SDK must expose Vulkan 1.3 and validation layers |
| VMA | vcpkg `vulkan-memory-allocator` | GPU memory allocations | Version locked by vcpkg baseline |
| GLM | vcpkg `glm` | Vector/matrix math | Version locked; build-wide radians and zero-to-one depth defines |
| EnTT | vcpkg `entt` | ECS | Pin 3.x API; do not silently move to a major API change |
| FastNoise2 | FetchContent | SIMD noise graphs | Pin release **v1.1.1**; source release is versioned in generation metadata |
| moodycamel ConcurrentQueue | vcpkg `concurrentqueue` | Bounded MPMC queue dependency | Version locked by vcpkg baseline; wrap behind project queue interface |
| miniaudio | vcpkg `miniaudio` | Device/mixer | Version locked; HRTF/occlusion DSP remains separate |
| Dear ImGui | vcpkg `imgui` | Debug tooling | Pin a docking-enabled package/commit; not player-facing retained UI |
| ENet | vcpkg `enet` | UDP transport | Version locked; libsodium supplies authenticated encryption |
| libsodium | vcpkg `libsodium` | Packet authentication/encryption | Version locked; session keys and nonce policy documented in protocol milestone |
| Zstd / LZ4 | vcpkg `zstd`, `lz4` | Network and save compression | Version locked; format IDs stored in region metadata |
| nlohmann-json / simdjson | vcpkg | Authoring JSON / runtime parsing | Version locked; validate schema before registry publish |
| LuaJIT + sol2 | vcpkg `luajit`, `sol2` | Script VM/bindings | Version locked; remove unsafe globals and limit capabilities/resources |
| Catch2 | vcpkg `catch2` or FetchContent | Test framework | v3.8.1 for current milestone |
| glslang / SPIRV-Cross | vcpkg | Shader compile/reflection | Pin tool versions with shader manifest |

The vcpkg builtin registry baseline is `27c5bb0a5135fc82649f2634cf0488342fd3b058` (18 December 2026). FastNoise2 v1.1.1 is fetched separately because it is not present in the selected vcpkg builtin registry. `vulkan-hpp` headers are supplied by the Vulkan SDK/header package; there is no separate vcpkg port pin in this manifest.

For native releases, lock vcpkg versions and the FastNoise2 source commit/tag. Store shader compiler version, FastNoise2 version, registry schema version, packet protocol version and worldgen graph version in build metadata. A dependency update requires the complete test suite and a deterministic worldgen replay comparison.
