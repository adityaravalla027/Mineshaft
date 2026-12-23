#include "mineshaft/persistence/region_file.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cerrno>
#include <cstring>
#include <limits>
#include <new>
#include <string>
#include <system_error>
#include <utility>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#endif

namespace mineshaft::persistence {
namespace {

std::atomic<std::uint64_t> g_temporary_sequence{1U};

[[nodiscard]] RegionFileResult failure(RegionFileError error, int native_error = 0,
                                       RegionCodecError codec_error = RegionCodecError::None) noexcept {
    return RegionFileResult{error, codec_error, native_error};
}

[[nodiscard]] bool inject(const RegionFileOptions& options, RegionFileFaultPoint point) noexcept {
    return options.fault_hook != nullptr && options.fault_hook(point, options.fault_context);
}

[[nodiscard]] bool is_valid_identity(const RegionIdentity& identity) noexcept {
    return identity.dimension <= std::numeric_limits<std::uint16_t>::max();
}

[[nodiscard]] bool same_region(const RegionIdentity& left, const RegionIdentity& right) noexcept {
    return left.region_x == right.region_x && left.region_z == right.region_z
        && left.dimension == right.dimension;
}

[[nodiscard]] std::string make_suffix() {
#ifdef _WIN32
    const auto process = static_cast<std::uint64_t>(GetCurrentProcessId());
#else
    const auto process = static_cast<std::uint64_t>(::getpid());
#endif
    const auto sequence = g_temporary_sequence.fetch_add(1U, std::memory_order_relaxed);
    return ".tmp." + std::to_string(process) + "." + std::to_string(sequence);
}

class RegionWriteLock final {
public:
    RegionWriteLock() = default;
    RegionWriteLock(const RegionWriteLock&) = delete;
    RegionWriteLock& operator=(const RegionWriteLock&) = delete;
    ~RegionWriteLock() { release(); }

    [[nodiscard]] bool acquire(const std::filesystem::path& path, int& native_error) noexcept {
#ifdef _WIN32
        try {
            const std::filesystem::path lock_path{path.native() + L".lock"};
            handle_ = CreateFileW(lock_path.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr,
                                  OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
            if (handle_ == INVALID_HANDLE_VALUE) {
                native_error = static_cast<int>(GetLastError());
                handle_ = INVALID_HANDLE_VALUE;
                return false;
            }
            return true;
        } catch (...) {
            native_error = ERROR_INVALID_NAME;
            return false;
        }
#else
        try {
            const std::filesystem::path lock_path{path.native() + ".lock"};
            descriptor_ = ::open(lock_path.c_str(), O_CREAT | O_RDWR | O_CLOEXEC, 0600);
            if (descriptor_ < 0) {
                native_error = errno;
                return false;
            }
            if (::flock(descriptor_, LOCK_EX | LOCK_NB) != 0) {
                native_error = errno;
                (void)::close(descriptor_);
                descriptor_ = -1;
                return false;
            }
            return true;
        } catch (...) {
            native_error = EINVAL;
            return false;
        }
#endif
    }

private:
    void release() noexcept {
#ifdef _WIN32
        if (handle_ != INVALID_HANDLE_VALUE) {
            (void)CloseHandle(handle_);
            handle_ = INVALID_HANDLE_VALUE;
        }
#else
        if (descriptor_ >= 0) {
            (void)::flock(descriptor_, LOCK_UN);
            (void)::close(descriptor_);
            descriptor_ = -1;
        }
#endif
    }
#ifdef _WIN32
    HANDLE handle_{INVALID_HANDLE_VALUE};
#else
    int descriptor_{-1};
#endif
};

struct OpenTemporary final {
#ifdef _WIN32
    HANDLE handle{INVALID_HANDLE_VALUE};
#else
    int descriptor{-1};
#endif
    std::filesystem::path path{};
};

[[nodiscard]] bool open_temporary(const std::filesystem::path& destination,
                                  OpenTemporary& temporary, int& native_error) noexcept {
    try {
        for (unsigned int attempt = 0U; attempt < 64U; ++attempt) {
            temporary.path = std::filesystem::path{destination.native() +
#ifdef _WIN32
                std::filesystem::path{make_suffix()}.native()
#else
                make_suffix()
#endif
            };
#ifdef _WIN32
            temporary.handle = CreateFileW(temporary.path.c_str(), GENERIC_WRITE, 0, nullptr,
                                           CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
            if (temporary.handle != INVALID_HANDLE_VALUE) return true;
            const DWORD code = GetLastError();
            if (code != ERROR_FILE_EXISTS && code != ERROR_ALREADY_EXISTS) {
                native_error = static_cast<int>(code);
                return false;
            }
#else
            temporary.descriptor = ::open(temporary.path.c_str(),
                O_CREAT | O_EXCL | O_WRONLY | O_CLOEXEC, 0600);
            if (temporary.descriptor >= 0) return true;
            if (errno != EEXIST) {
                native_error = errno;
                return false;
            }
#endif
        }
#ifdef _WIN32
        native_error = ERROR_FILE_EXISTS;
#else
        native_error = EEXIST;
#endif
        return false;
    } catch (...) {
#ifdef _WIN32
        native_error = ERROR_INVALID_NAME;
#else
        native_error = EINVAL;
#endif
        return false;
    }
}

void close_temporary(OpenTemporary& temporary) noexcept {
#ifdef _WIN32
    if (temporary.handle != INVALID_HANDLE_VALUE) {
        (void)CloseHandle(temporary.handle);
        temporary.handle = INVALID_HANDLE_VALUE;
    }
#else
    if (temporary.descriptor >= 0) {
        (void)::close(temporary.descriptor);
        temporary.descriptor = -1;
    }
#endif
}

void remove_temporary(const OpenTemporary& temporary) noexcept {
    std::error_code ignored;
    (void)std::filesystem::remove(temporary.path, ignored);
}

[[nodiscard]] bool write_and_sync(OpenTemporary& temporary, std::span<const std::byte> bytes,
                                  int& native_error) noexcept {
    std::size_t written = 0U;
    while (written < bytes.size()) {
#ifdef _WIN32
        const std::size_t remaining = bytes.size() - written;
        const DWORD request = static_cast<DWORD>(std::min<std::size_t>(remaining,
            static_cast<std::size_t>(std::numeric_limits<DWORD>::max())));
        DWORD actual = 0U;
        if (!WriteFile(temporary.handle, bytes.data() + written, request, &actual, nullptr)
            || actual == 0U) {
            native_error = static_cast<int>(GetLastError());
            return false;
        }
        written += static_cast<std::size_t>(actual);
#else
        const ssize_t actual = ::write(temporary.descriptor, bytes.data() + written,
                                       bytes.size() - written);
        if (actual < 0) {
            if (errno == EINTR) continue;
            native_error = errno;
            return false;
        }
        if (actual == 0) { native_error = EIO; return false; }
        written += static_cast<std::size_t>(actual);
#endif
    }
#ifdef _WIN32
    if (!FlushFileBuffers(temporary.handle)) {
        native_error = static_cast<int>(GetLastError());
        return false;
    }
#else
    if (::fsync(temporary.descriptor) != 0) {
        native_error = errno;
        return false;
    }
#endif
    return true;
}

[[nodiscard]] bool replace_file(const std::filesystem::path& temporary,
                                const std::filesystem::path& destination,
                                int& native_error) noexcept {
#ifdef _WIN32
    if (!MoveFileExW(temporary.c_str(), destination.c_str(),
                     MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        native_error = static_cast<int>(GetLastError());
        return false;
    }
#else
    if (::rename(temporary.c_str(), destination.c_str()) != 0) {
        native_error = errno;
        return false;
    }
#endif
    return true;
}

[[nodiscard]] bool sync_parent_directory(const std::filesystem::path& destination,
                                         int& native_error) noexcept {
#ifdef _WIN32
    // MoveFileExW(MOVEFILE_WRITE_THROUGH) requests that the move operation be
    // flushed before the call returns. Windows does not expose a portable
    // directory fsync equivalent for ordinary filesystems.
    (void)destination;
    (void)native_error;
    return true;
#else
    const std::filesystem::path parent = destination.has_parent_path()
        ? destination.parent_path() : std::filesystem::path{"."};
    const int directory = ::open(parent.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (directory < 0) { native_error = errno; return false; }
    const bool ok = (::fsync(directory) == 0);
    if (!ok) native_error = errno;
    (void)::close(directory);
    return ok;
#endif
}

[[nodiscard]] RegionFileResult atomic_write_bytes(const std::filesystem::path& destination,
                                                   std::span<const std::byte> bytes,
                                                   const RegionFileOptions& options,
                                                   bool invoke_hooks) noexcept {
    OpenTemporary temporary{};
    int native_error = 0;
    if (!open_temporary(destination, temporary, native_error)) {
        return failure(RegionFileError::IoError, native_error);
    }
    if (!write_and_sync(temporary, bytes, native_error)) {
        close_temporary(temporary);
        remove_temporary(temporary);
        return failure(RegionFileError::IoError, native_error);
    }
    close_temporary(temporary);
    if (invoke_hooks && inject(options, RegionFileFaultPoint::AfterTemporaryFileSynced)) {
        remove_temporary(temporary);
        return failure(RegionFileError::InjectedFailure);
    }
    if (invoke_hooks && inject(options, RegionFileFaultPoint::BeforePrimaryReplace)) {
        remove_temporary(temporary);
        return failure(RegionFileError::InjectedFailure);
    }
    if (!replace_file(temporary.path, destination, native_error)) {
        remove_temporary(temporary);
        return failure(RegionFileError::IoError, native_error);
    }
    if (!sync_parent_directory(destination, native_error)) {
        return failure(RegionFileError::DurabilityUncertain, native_error);
    }
    return {};
}

[[nodiscard]] RegionFileResult read_file_bounded(const std::filesystem::path& path,
                                                  std::uint64_t maximum_bytes,
                                                  std::vector<std::byte>& output) noexcept {
    try {
        std::error_code error;
        const std::uintmax_t file_bytes = std::filesystem::file_size(path, error);
        if (error) {
#ifdef _WIN32
            return failure(RegionFileError::IoError, static_cast<int>(error.value()));
#else
            return failure(RegionFileError::IoError, error.value());
#endif
        }
        if (file_bytes > maximum_bytes || file_bytes > std::numeric_limits<std::size_t>::max()) {
            return failure(RegionFileError::FileTooLarge);
        }
        std::vector<std::byte> candidate(static_cast<std::size_t>(file_bytes));
#ifdef _WIN32
        HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE
                                  | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                                  FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
        if (file == INVALID_HANDLE_VALUE) return failure(RegionFileError::IoError, static_cast<int>(GetLastError()));
        std::size_t read_total = 0U;
        while (read_total < candidate.size()) {
            const DWORD request = static_cast<DWORD>(std::min<std::size_t>(candidate.size() - read_total,
                static_cast<std::size_t>(std::numeric_limits<DWORD>::max())));
            DWORD actual = 0U;
            if (!ReadFile(file, candidate.data() + read_total, request, &actual, nullptr) || actual == 0U) {
                const int code = static_cast<int>(GetLastError());
                (void)CloseHandle(file);
                return failure(RegionFileError::IoError, code);
            }
            read_total += static_cast<std::size_t>(actual);
        }
        (void)CloseHandle(file);
#else
        const int file = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
        if (file < 0) return failure(RegionFileError::IoError, errno);
        struct stat info{};
        if (::fstat(file, &info) != 0) {
            const int code = errno; (void)::close(file);
            return failure(RegionFileError::IoError, code);
        }
        if (info.st_size < 0 || static_cast<std::uint64_t>(info.st_size) > maximum_bytes
            || static_cast<std::uint64_t>(info.st_size) != file_bytes) {
            (void)::close(file);
            return failure(RegionFileError::FileTooLarge);
        }
        std::size_t read_total = 0U;
        while (read_total < candidate.size()) {
            const ssize_t actual = ::read(file, candidate.data() + read_total, candidate.size() - read_total);
            if (actual < 0) {
                if (errno == EINTR) continue;
                const int code = errno; (void)::close(file);
                return failure(RegionFileError::IoError, code);
            }
            if (actual == 0) { (void)::close(file); return failure(RegionFileError::IoError, EIO); }
            read_total += static_cast<std::size_t>(actual);
        }
        (void)::close(file);
#endif
        output = std::move(candidate);
        return {};
    } catch (const std::bad_alloc&) {
        return failure(RegionFileError::AllocationFailure);
    } catch (...) {
        return failure(RegionFileError::IoError);
    }
}

[[nodiscard]] constexpr std::uint16_t read_u16(const std::byte* data) noexcept {
    return static_cast<std::uint16_t>(std::to_integer<std::uint8_t>(data[0]))
        | static_cast<std::uint16_t>(static_cast<std::uint16_t>(std::to_integer<std::uint8_t>(data[1])) << 8U);
}

[[nodiscard]] constexpr std::uint32_t read_u32(const std::byte* data) noexcept {
    std::uint32_t value = 0U;
    for (unsigned int index = 0U; index < 4U; ++index) {
        value |= static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(data[index])) << (index * 8U);
    }
    return value;
}

[[nodiscard]] bool validate_region_image(std::span<const std::byte> bytes,
                                         const RegionFileOptions& options,
                                         const RegionIdentity& expected_identity) noexcept {
    if (bytes.size() > options.maximum_file_bytes) return false;
    RegionMetadata metadata{};
    if (decode_region_metadata(bytes, bytes.size(), metadata) != RegionCodecError::None
        || !same_region(metadata.identity, expected_identity)) return false;
    for (const RegionDirectoryEntry& entry : metadata.entries) {
        if (entry.offset == 0U && entry.stored_bytes == 0U && entry.raw_bytes == 0U
            && entry.payload_crc32c == 0U && entry.schema_flags == 0U) continue;
        if (entry.raw_bytes > options.maximum_chunk_payload_bytes) return false;
        if (entry.offset > bytes.size()) return false;
        const std::size_t offset = static_cast<std::size_t>(entry.offset);
        const std::size_t record_size = kChunkRecordHeaderBytes + static_cast<std::size_t>(entry.stored_bytes);
        if (record_size > bytes.size() - offset) return false;
        const std::span<const std::byte> record = bytes.subspan(offset, record_size);
        const std::byte* header = record.data();
        if (read_u32(header) != kChunkRecordMagic
            || read_u16(header + 4U) != kChunkRecordVersion
            || read_u16(header + 6U) != kChunkRecordHeaderBytes
            || read_u32(header + 12U) != entry.raw_bytes
            || read_u32(header + 20U) != crc32c(record.first(20U))) return false;
        const std::span<const std::byte> payload = record.subspan(kChunkRecordHeaderBytes);
        if (crc32c(payload) != read_u32(header + 16U)
            || crc32c(payload) != entry.payload_crc32c) return false;
    }
    return true;
}

[[nodiscard]] RegionFileResult decode_region_bytes(std::span<const std::byte> bytes,
                                                     const RegionFileOptions& options,
                                                     std::optional<RegionIdentity> expected,
                                                     LoadedRegion& output) noexcept {
    if (bytes.size() > options.maximum_file_bytes) return failure(RegionFileError::FileTooLarge);
    LoadedRegion candidate{};
    const RegionCodecError metadata_error = decode_region_metadata(bytes, bytes.size(), candidate.metadata);
    if (metadata_error != RegionCodecError::None) return failure(RegionFileError::CodecError, 0, metadata_error);
    if (expected.has_value() && !same_region(candidate.metadata.identity, *expected)) {
        return failure(RegionFileError::IdentityMismatch);
    }
    try {
        candidate.chunks.reserve(kRegionChunkCount);
        for (std::size_t slot = 0U; slot < candidate.metadata.entries.size(); ++slot) {
            const RegionDirectoryEntry& entry = candidate.metadata.entries[slot];
            if (entry.offset == 0U && entry.stored_bytes == 0U && entry.raw_bytes == 0U
                && entry.payload_crc32c == 0U && entry.schema_flags == 0U) continue;
            if (entry.raw_bytes > options.maximum_chunk_payload_bytes) return failure(RegionFileError::FileTooLarge);
            const std::size_t offset = static_cast<std::size_t>(entry.offset);
            const std::size_t record_size = kChunkRecordHeaderBytes + static_cast<std::size_t>(entry.stored_bytes);
            if (offset > bytes.size() || record_size > bytes.size() - offset) {
                return failure(RegionFileError::CodecError, 0, RegionCodecError::RecordOutOfBounds);
            }
            RegionChunkData chunk{};
            chunk.slot = static_cast<std::uint16_t>(slot);
            chunk.payload.resize(entry.raw_bytes);
            const RegionCodecError record_error = decode_chunk_record(bytes.subspan(offset, record_size),
                entry, chunk.payload, chunk.generation);
            if (record_error != RegionCodecError::None) return failure(RegionFileError::CodecError, 0, record_error);
            candidate.chunks.push_back(std::move(chunk));
        }
    } catch (const std::bad_alloc&) {
        return failure(RegionFileError::AllocationFailure);
    } catch (...) {
        return failure(RegionFileError::InvalidRequest);
    }
    output = std::move(candidate);
    return {};
}

enum class ExistingCopyState : std::uint8_t { Missing, Invalid, Valid };

struct ExistingCopy final {
    ExistingCopyState state{ExistingCopyState::Missing};
    RegionMetadata metadata{};
    std::vector<std::byte> bytes{};
    RegionFileResult error{};
};

[[nodiscard]] bool is_missing_file_error(int native_error) noexcept {
#ifdef _WIN32
    return native_error == ERROR_FILE_NOT_FOUND || native_error == ERROR_PATH_NOT_FOUND;
#else
    return native_error == ENOENT;
#endif
}

[[nodiscard]] ExistingCopy inspect_existing_copy(const std::filesystem::path& path,
                                                   const RegionFileOptions& options) noexcept {
    ExistingCopy copy{};
    copy.error = read_file_bounded(path, options.maximum_file_bytes, copy.bytes);
    if (!copy.error) {
        if (copy.error.error == RegionFileError::IoError && is_missing_file_error(copy.error.native_error)) {
            copy.state = ExistingCopyState::Missing;
            copy.error = {};
            return copy;
        }
        return copy;
    }

    if (decode_region_metadata(copy.bytes, copy.bytes.size(), copy.metadata) != RegionCodecError::None
        || !validate_region_image(copy.bytes, options, copy.metadata.identity)) {
        copy.state = ExistingCopyState::Invalid;
        copy.bytes.clear();
        copy.error = {};
        return copy;
    }
    copy.state = ExistingCopyState::Valid;
    return copy;
}

[[nodiscard]] RegionFileResult ensure_parent(const std::filesystem::path& path,
                                             const RegionFileOptions& options) noexcept {
    try {
        if (path.empty() || path.filename().empty()) return failure(RegionFileError::InvalidPath);
        const std::filesystem::path parent = path.has_parent_path() ? path.parent_path() : std::filesystem::path{"."};
        std::error_code error;
        if (options.create_parent_directories) {
            (void)std::filesystem::create_directories(parent, error);
            if (error) return failure(RegionFileError::DirectoryCreationFailed, error.value());
        } else if (!std::filesystem::is_directory(parent, error) || error) {
            return failure(RegionFileError::DirectoryCreationFailed, error.value());
        }
        return {};
    } catch (...) {
        return failure(RegionFileError::InvalidPath);
    }
}

} // namespace

std::filesystem::path RegionFileStore::backup_path(const std::filesystem::path& path) {
#ifdef _WIN32
    return std::filesystem::path{path.native() + L".bak"};
#else
    return std::filesystem::path{path.native() + ".bak"};
#endif
}

RegionFileResult RegionFileStore::write_atomic(const std::filesystem::path& path,
                                                const RegionIdentity& identity,
                                                std::span<const RegionChunkInput> chunks,
                                                const RegionFileOptions& options) noexcept {
    if (!is_valid_identity(identity) || options.maximum_file_bytes < kRegionMetadataBytes
        || options.maximum_chunk_payload_bytes == 0U || chunks.size() > kRegionChunkCount) {
        return failure(RegionFileError::InvalidRequest);
    }
    const RegionFileResult parent_result = ensure_parent(path, options);
    if (!parent_result) return parent_result;
    RegionWriteLock lock{};
    int native_error = 0;
    if (!lock.acquire(path, native_error)) {
#ifdef _WIN32
        if (native_error == ERROR_SHARING_VIOLATION || native_error == ERROR_LOCK_VIOLATION) return failure(RegionFileError::Busy, native_error);
#else
        if (native_error == EWOULDBLOCK || native_error == EAGAIN) return failure(RegionFileError::Busy, native_error);
#endif
        return failure(RegionFileError::IoError, native_error);
    }
    try {
        RegionMetadata metadata{};
        metadata.identity = identity;
        std::array<bool, kRegionChunkCount> seen{};
        std::uint64_t total_bytes = kRegionMetadataBytes;
        for (const RegionChunkInput& chunk : chunks) {
            if (chunk.slot >= kRegionChunkCount) return failure(RegionFileError::InvalidRequest);
            if (seen[chunk.slot]) return failure(RegionFileError::DuplicateSlot);
            seen[chunk.slot] = true;
            if (chunk.payload.size() > options.maximum_chunk_payload_bytes) return failure(RegionFileError::FileTooLarge);
            if (chunk.payload.size() > std::numeric_limits<std::uint32_t>::max() - kChunkRecordHeaderBytes) {
                return failure(RegionFileError::PayloadTooLarge);
            }
            const std::uint64_t record_bytes = kChunkRecordHeaderBytes + static_cast<std::uint64_t>(chunk.payload.size());
            if (record_bytes > std::numeric_limits<std::uint64_t>::max() - total_bytes) return failure(RegionFileError::FileTooLarge);
            RegionDirectoryEntry& entry = metadata.entries[chunk.slot];
            entry.offset = total_bytes;
            entry.stored_bytes = static_cast<std::uint32_t>(chunk.payload.size());
            entry.raw_bytes = static_cast<std::uint32_t>(chunk.payload.size());
            entry.payload_crc32c = crc32c(chunk.payload);
            entry.schema_flags = kRegionSchemaFlagsV1;
            total_bytes += record_bytes;
        }
        if (total_bytes > options.maximum_file_bytes || total_bytes > std::numeric_limits<std::size_t>::max()) {
            return failure(RegionFileError::FileTooLarge);
        }
        std::vector<std::byte> image(static_cast<std::size_t>(total_bytes));
        const RegionCodecError metadata_error = encode_region_metadata(metadata, image);
        if (metadata_error != RegionCodecError::None) return failure(RegionFileError::CodecError, 0, metadata_error);
        std::uint64_t cursor = kRegionMetadataBytes;
        for (const RegionChunkInput& chunk : chunks) {
            const std::size_t remaining = image.size() - static_cast<std::size_t>(cursor);
            std::uint32_t written = 0U;
            const RegionCodecError record_error = encode_chunk_record(chunk.generation, chunk.payload,
                std::span<std::byte>{image}.subspan(static_cast<std::size_t>(cursor), remaining), written);
            if (record_error != RegionCodecError::None) return failure(RegionFileError::CodecError, 0, record_error);
            cursor += written;
        }

        // A region revision is monotonic. A late worker must not overwrite a newer
        // save after acquiring the per-region lock. The validated backup participates
        // in this check so a corrupt primary cannot hide a newer committed image.
        ExistingCopy primary_copy = inspect_existing_copy(path, options);
        if (!primary_copy.error) return primary_copy.error;
        ExistingCopy backup_copy = inspect_existing_copy(backup_path(path), options);
        if (!backup_copy.error) return backup_copy.error;
        for (const ExistingCopy* copy : {&primary_copy, &backup_copy}) {
            if (copy->state == ExistingCopyState::Valid && !same_region(copy->metadata.identity, identity)) {
                return failure(RegionFileError::IdentityMismatch);
            }
        }
        const ExistingCopy* newest_copy = nullptr;
        if (primary_copy.state == ExistingCopyState::Valid) newest_copy = &primary_copy;
        if (backup_copy.state == ExistingCopyState::Valid
            && (newest_copy == nullptr
                || backup_copy.metadata.identity.saved_revision > newest_copy->metadata.identity.saved_revision)) {
            newest_copy = &backup_copy;
        }
        if (newest_copy != nullptr) {
            const std::uint64_t current_revision = newest_copy->metadata.identity.saved_revision;
            if (identity.saved_revision < current_revision) return failure(RegionFileError::StaleRevision);
            if (identity.saved_revision == current_revision) {
                if (newest_copy->bytes != image) return failure(RegionFileError::RevisionConflict);
                if (newest_copy == &primary_copy) {
                    // Idempotent retry of the exact image already in the primary.
                    return {};
                }
                // The backup is the newest valid copy (the primary is missing,
                // corrupt or stale). Continue through atomic replacement to repair it.
            }
        }

        OpenTemporary temporary{};
        if (!open_temporary(path, temporary, native_error)) return failure(RegionFileError::IoError, native_error);
        if (!write_and_sync(temporary, image, native_error)) {
            close_temporary(temporary); remove_temporary(temporary);
            return failure(RegionFileError::IoError, native_error);
        }
        close_temporary(temporary);
        if (inject(options, RegionFileFaultPoint::AfterTemporaryFileSynced)) {
            remove_temporary(temporary);
            return failure(RegionFileError::InjectedFailure);
        }

        if (options.keep_previous_valid_backup && newest_copy != nullptr) {
            const RegionFileResult backup_result = atomic_write_bytes(
                backup_path(path), newest_copy->bytes, options, false);
            if (!backup_result) { remove_temporary(temporary); return backup_result; }
            if (inject(options, RegionFileFaultPoint::AfterBackupSynced)) {
                remove_temporary(temporary);
                return failure(RegionFileError::InjectedFailure);
            }
        }
        if (inject(options, RegionFileFaultPoint::BeforePrimaryReplace)) {
            remove_temporary(temporary);
            return failure(RegionFileError::InjectedFailure);
        }
        if (!replace_file(temporary.path, path, native_error)) {
            remove_temporary(temporary);
            return failure(RegionFileError::IoError, native_error);
        }
        if (!sync_parent_directory(path, native_error)) return failure(RegionFileError::DurabilityUncertain, native_error);
        return {};
    } catch (const std::bad_alloc&) {
        return failure(RegionFileError::AllocationFailure);
    } catch (...) {
        return failure(RegionFileError::IoError);
    }
}

RegionFileResult RegionFileStore::read_with_recovery(const std::filesystem::path& path,
                                                      LoadedRegion& output,
                                                      const RegionFileOptions& options,
                                                      std::optional<RegionIdentity> expected_identity) noexcept {
    if (path.empty() || path.filename().empty() || options.maximum_file_bytes < kRegionMetadataBytes) {
        return failure(RegionFileError::InvalidRequest);
    }
    std::vector<std::byte> primary_bytes{};
    RegionFileResult primary_read = read_file_bounded(path, options.maximum_file_bytes, primary_bytes);
    if (primary_read) {
        LoadedRegion primary{};
        const RegionFileResult primary_decode = decode_region_bytes(primary_bytes, options,
            expected_identity, primary);
        if (primary_decode) {
            output = std::move(primary);
            return {};
        }
        primary_read = primary_decode;
    }

    std::vector<std::byte> backup_bytes{};
    const RegionFileResult backup_read = read_file_bounded(backup_path(path), options.maximum_file_bytes, backup_bytes);
    if (!backup_read) return failure(RegionFileError::NoValidCopy, backup_read.native_error, backup_read.codec_error);
    LoadedRegion recovered{};
    const RegionFileResult backup_decode = decode_region_bytes(backup_bytes, options, expected_identity, recovered);
    if (!backup_decode) return failure(RegionFileError::NoValidCopy, backup_decode.native_error, backup_decode.codec_error);
    recovered.recovered_from_backup = true;

    if (options.repair_primary_from_backup) {
        const RegionFileResult parent_result = ensure_parent(path, options);
        if (!parent_result) return parent_result;
        RegionWriteLock lock{};
        int native_error = 0;
        if (!lock.acquire(path, native_error)) return failure(RegionFileError::Busy, native_error);
        // A writer may have committed a newer valid primary while this recovery
        // reader was validating the backup. Never overwrite that newer commit.
        std::vector<std::byte> current_bytes{};
        const RegionFileResult current_read = read_file_bounded(path, options.maximum_file_bytes, current_bytes);
        if (current_read) {
            LoadedRegion current_region{};
            const RegionFileResult current_decode = decode_region_bytes(current_bytes, options,
                expected_identity, current_region);
            if (current_decode) {
                output = std::move(current_region);
                return {};
            }
        }
        const RegionFileResult repair = atomic_write_bytes(path, backup_bytes, options, false);
        if (!repair) return repair;
        recovered.primary_repaired = true;
    }
    output = std::move(recovered);
    (void)primary_read;
    return {};
}

} // namespace mineshaft::persistence
