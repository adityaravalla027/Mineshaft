#pragma once

#include "mineshaft/persistence/region_codec.hpp"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <vector>

namespace mineshaft::persistence {

struct RegionChunkInput final {
    std::uint16_t slot{};
    std::uint32_t generation{};
    std::span<const std::byte> payload{};
};

struct RegionChunkData final {
    std::uint16_t slot{};
    std::uint32_t generation{};
    std::vector<std::byte> payload{};
};

struct LoadedRegion final {
    RegionMetadata metadata{};
    std::vector<RegionChunkData> chunks{};
    bool recovered_from_backup{};
    bool primary_repaired{};
};

enum class RegionFileError : std::uint8_t {
    None,
    InvalidPath,
    DirectoryCreationFailed,
    Busy,
    IoError,
    FileTooLarge,
    InvalidRequest,
    DuplicateSlot,
    PayloadTooLarge,
    CodecError,
    IdentityMismatch,
    StaleRevision,
    RevisionConflict,
    NoValidCopy,
    AllocationFailure,
    InjectedFailure,
    DurabilityUncertain
};

enum class RegionFileFaultPoint : std::uint8_t {
    AfterTemporaryFileSynced,
    AfterBackupSynced,
    BeforePrimaryReplace
};

// Returning true injects a controlled I/O failure at the named transaction point.
// The hook is intended for deterministic recovery tests and diagnostics.
using RegionFileFaultHook = bool (*)(RegionFileFaultPoint point, void* context) noexcept;

struct RegionFileOptions final {
    std::uint64_t maximum_file_bytes{256ULL * 1024ULL * 1024ULL};
    std::uint32_t maximum_chunk_payload_bytes{16U * 1024U * 1024U};
    bool create_parent_directories{true};
    bool keep_previous_valid_backup{true};
    bool repair_primary_from_backup{false};
    RegionFileFaultHook fault_hook{};
    void* fault_context{};
};

struct RegionFileResult final {
    RegionFileError error{RegionFileError::None};
    RegionCodecError codec_error{RegionCodecError::None};
    int native_error{};
    [[nodiscard]] explicit operator bool() const noexcept { return error == RegionFileError::None; }
};

class RegionFileStore final {
public:
    // Writes one complete immutable region image. A same-directory temporary file
    // is fully written and synced before atomic replacement. A validated previous
    // image is retained as <path>.bak when enabled. One writer per region is allowed.
    [[nodiscard]] static RegionFileResult write_atomic(
        const std::filesystem::path& path,
        const RegionIdentity& identity,
        std::span<const RegionChunkInput> chunks,
        const RegionFileOptions& options = {}) noexcept;

    // Reads the primary image first, then the validated .bak copy. The output object
    // is unchanged on failure. Optional primary repair is itself an atomic replace.
    [[nodiscard]] static RegionFileResult read_with_recovery(
        const std::filesystem::path& path,
        LoadedRegion& output,
        const RegionFileOptions& options = {},
        std::optional<RegionIdentity> expected_identity = std::nullopt) noexcept;

    [[nodiscard]] static std::filesystem::path backup_path(const std::filesystem::path& path);
};

} // namespace mineshaft::persistence
