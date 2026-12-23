#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace mineshaft::render {

enum class StagingError : std::uint8_t {
    None,
    InvalidBackingMemory,
    InvalidSize,
    InvalidAlignment,
    OutOfSpace,
    RecordQueueFull,
    InvalidOrStaleSlice,
    NotMostRecentReservation,
    TimelineValueOutOfOrder,
};

struct StagingSlice final {
    std::uint64_t sequence{};
    std::size_t offset{};
    std::size_t size{};
    [[nodiscard]] constexpr explicit operator bool() const noexcept { return sequence != 0U; }
};

struct StagingReservation final {
    StagingError error{StagingError::None};
    StagingSlice slice{};
    [[nodiscard]] constexpr explicit operator bool() const noexcept { return error == StagingError::None && static_cast<bool>(slice); }
};

// Non-owning allocator over a persistently mapped VMA buffer. One render thread
// owns reserve/commit/retire; GPU visibility and non-coherent flushes remain the
// Vulkan backend's responsibility. A slice may be reused only after its
// committed timeline-semaphore value has completed.
class StagingRing final {
public:
    static constexpr std::size_t kMaxInFlightAllocations = 512U;

    explicit StagingRing(std::span<std::byte> mapped_memory) noexcept;

    StagingRing(const StagingRing&) = delete;
    StagingRing& operator=(const StagingRing&) = delete;

    [[nodiscard]] bool valid() const noexcept { return valid_; }
    [[nodiscard]] std::size_t capacity() const noexcept { return mapped_.size(); }
    [[nodiscard]] std::size_t in_flight_count() const noexcept { return count_; }
    [[nodiscard]] std::size_t free_bytes() const noexcept;

    [[nodiscard]] StagingReservation reserve(std::size_t bytes, std::size_t alignment) noexcept;
    [[nodiscard]] StagingError commit(StagingSlice slice, std::uint64_t retire_timeline_value) noexcept;
    [[nodiscard]] StagingError cancel(StagingSlice slice) noexcept; // Last uncommitted reservation only.
    [[nodiscard]] std::size_t retire(std::uint64_t completed_timeline_value) noexcept;
    [[nodiscard]] std::span<std::byte> view(StagingSlice slice) noexcept;

private:
    struct Record final {
        std::uint64_t sequence{};
        std::uint64_t previous_head_absolute{};
        std::uint64_t begin_absolute{};
        std::uint64_t end_absolute{};
        std::uint64_t retire_value{};
        std::size_t offset{};
        std::size_t size{};
        bool committed{};
    };

    [[nodiscard]] bool align_absolute(std::uint64_t input, std::size_t alignment,
                                      std::uint64_t& output) const noexcept;
    [[nodiscard]] Record* find_record(StagingSlice slice) noexcept;

    std::span<std::byte> mapped_{};
    std::array<Record, kMaxInFlightAllocations> records_{};
    std::uint64_t head_absolute_{};
    std::uint64_t tail_absolute_{};
    std::uint64_t next_sequence_{1U};
    std::uint64_t last_committed_timeline_{};
    std::size_t first_record_{};
    std::size_t count_{};
    bool valid_{};
};

} // namespace mineshaft::render
