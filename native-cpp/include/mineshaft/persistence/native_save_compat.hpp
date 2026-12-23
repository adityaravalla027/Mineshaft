#pragma once

#include <cstdint>

namespace mineshaft::persistence {

// Save-v7 is the first Android save version that can contain the appended
// OakLog/OakLeaves/CraftingTable block states. Version 8 additionally persists an in-progress crafting session. Versions 1–6 retain the
// original eight-state world-edit range, regardless of the current registry.
inline constexpr std::uint32_t kNativeSaveCurrentVersion = 8U;
inline constexpr std::uint32_t kNativeSaveBlockStateVersion = 7U;
inline constexpr std::uint32_t kLegacyNativeSaveBlockStateCount = 8U;

[[nodiscard]] constexpr bool is_supported_native_save_version(
    std::uint32_t version) noexcept {
    return version >= 1U && version <= kNativeSaveCurrentVersion;
}

[[nodiscard]] constexpr bool is_valid_native_save_block_state(
    std::uint32_t save_version, std::uint32_t state_id,
    std::uint32_t current_registered_state_count) noexcept {
    if (!is_supported_native_save_version(save_version)) return false;
    const std::uint32_t allowed_count = save_version >= kNativeSaveBlockStateVersion
        ? current_registered_state_count
        : kLegacyNativeSaveBlockStateCount;
    return state_id < allowed_count;
}

} // namespace mineshaft::persistence
