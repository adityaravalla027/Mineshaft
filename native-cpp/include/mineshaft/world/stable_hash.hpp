#pragma once

#include "mineshaft/core/types.hpp"
#include "mineshaft/world/chunk_column.hpp"

#include <cstdint>

namespace mineshaft::world {

inline constexpr std::uint32_t kColumnStateHashVersion = 1U;

// Stable, non-cryptographic fingerprint of the canonical column content.
// Includes dimension and signed chunk coordinates; excludes palette layout,
// allocator addresses, revisions and generation progress.
[[nodiscard]] std::uint64_t hash_column_state(const ChunkColumn& column,
                                              DimensionId dimension) noexcept;

} // namespace mineshaft::world
