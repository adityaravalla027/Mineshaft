#include "mineshaft/render/staging_ring.hpp"

#include <bit>
#include <cstdint>
#include <limits>

namespace mineshaft::render {

StagingRing::StagingRing(std::span<std::byte> mapped_memory) noexcept
    : mapped_(mapped_memory), valid_(mapped_.data() != nullptr && mapped_.size() > 0U) {}

std::size_t StagingRing::free_bytes() const noexcept {
    if (!valid_) {
        return 0U;
    }
    const auto used = head_absolute_ - tail_absolute_;
    if (used >= static_cast<std::uint64_t>(mapped_.size())) {
        return 0U;
    }
    return mapped_.size() - static_cast<std::size_t>(used);
}

bool StagingRing::align_absolute(std::uint64_t input, std::size_t alignment,
                                 std::uint64_t& output) const noexcept {
    const auto base = reinterpret_cast<std::uintptr_t>(mapped_.data());
    const auto base_remainder = static_cast<std::uint64_t>(base % alignment);
    const auto input_remainder = input % static_cast<std::uint64_t>(alignment);
    const auto remainder = (base_remainder + input_remainder) % static_cast<std::uint64_t>(alignment);
    const auto padding = (static_cast<std::uint64_t>(alignment) - remainder) % static_cast<std::uint64_t>(alignment);
    if (input > std::numeric_limits<std::uint64_t>::max() - padding) {
        return false;
    }
    output = input + padding;
    return true;
}

StagingReservation StagingRing::reserve(std::size_t bytes, std::size_t alignment) noexcept {
    if (!valid_) {
        return {StagingError::InvalidBackingMemory, {}};
    }
    if (bytes == 0U || bytes > mapped_.size()) {
        return {StagingError::InvalidSize, {}};
    }
    if (alignment == 0U || !std::has_single_bit(alignment)) {
        return {StagingError::InvalidAlignment, {}};
    }
    if (count_ == records_.size()) {
        return {StagingError::RecordQueueFull, {}};
    }

    std::uint64_t candidate{};
    if (!align_absolute(head_absolute_, alignment, candidate)) {
        return {StagingError::OutOfSpace, {}};
    }
    const auto capacity64 = static_cast<std::uint64_t>(mapped_.size());
    auto physical = candidate % capacity64;
    const auto bytes64 = static_cast<std::uint64_t>(bytes);
    if (physical > capacity64 - bytes64) {
        const auto wrap_padding = capacity64 - physical;
        if (candidate > std::numeric_limits<std::uint64_t>::max() - wrap_padding) {
            return {StagingError::OutOfSpace, {}};
        }
        candidate += wrap_padding;
        if (!align_absolute(candidate, alignment, candidate)) {
            return {StagingError::OutOfSpace, {}};
        }
        physical = candidate % capacity64;
        if (physical > capacity64 - bytes64) {
            return {StagingError::OutOfSpace, {}};
        }
    }
    if (candidate > std::numeric_limits<std::uint64_t>::max() - bytes64) {
        return {StagingError::OutOfSpace, {}};
    }
    const auto end_absolute = candidate + bytes64;
    if (end_absolute < tail_absolute_ || end_absolute - tail_absolute_ > capacity64) {
        return {StagingError::OutOfSpace, {}};
    }

    const std::size_t slot = (first_record_ + count_) % records_.size();
    if (next_sequence_ == 0U || next_sequence_ == std::numeric_limits<std::uint64_t>::max()) {
        return {StagingError::OutOfSpace, {}};
    }
    const std::uint64_t sequence = next_sequence_++;
    records_[slot] = Record{
        .sequence = sequence,
        .previous_head_absolute = head_absolute_,
        .begin_absolute = candidate,
        .end_absolute = end_absolute,
        .retire_value = 0U,
        .offset = static_cast<std::size_t>(physical),
        .size = bytes,
        .committed = false,
    };
    ++count_;
    head_absolute_ = end_absolute;
    return {StagingError::None, {sequence, static_cast<std::size_t>(physical), bytes}};
}

StagingRing::Record* StagingRing::find_record(StagingSlice slice) noexcept {
    if (!slice) {
        return nullptr;
    }
    for (std::size_t i = 0U; i < count_; ++i) {
        const auto slot = (first_record_ + i) % records_.size();
        auto& record = records_[slot];
        if (record.sequence == slice.sequence && record.offset == slice.offset && record.size == slice.size) {
            return &record;
        }
    }
    return nullptr;
}

StagingError StagingRing::commit(StagingSlice slice, std::uint64_t retire_timeline_value) noexcept {
    Record* const record = find_record(slice);
    if (record == nullptr || record->committed) {
        return StagingError::InvalidOrStaleSlice;
    }
    if (retire_timeline_value < last_committed_timeline_) {
        return StagingError::TimelineValueOutOfOrder;
    }
    record->retire_value = retire_timeline_value;
    record->committed = true;
    last_committed_timeline_ = retire_timeline_value;
    return StagingError::None;
}

StagingError StagingRing::cancel(StagingSlice slice) noexcept {
    Record* const record = find_record(slice);
    if (record == nullptr || record->committed) {
        return StagingError::InvalidOrStaleSlice;
    }
    const std::size_t last_slot = (first_record_ + count_ - 1U) % records_.size();
    if (&records_[last_slot] != record) {
        return StagingError::NotMostRecentReservation;
    }
    head_absolute_ = record->previous_head_absolute;
    *record = {};
    --count_;
    if (count_ == 0U) {
        tail_absolute_ = head_absolute_;
    }
    return StagingError::None;
}

std::size_t StagingRing::retire(std::uint64_t completed_timeline_value) noexcept {
    std::size_t retired = 0U;
    while (count_ > 0U) {
        Record& record = records_[first_record_];
        if (!record.committed || record.retire_value > completed_timeline_value) {
            break;
        }
        tail_absolute_ = record.end_absolute;
        record = {};
        first_record_ = (first_record_ + 1U) % records_.size();
        --count_;
        ++retired;
    }
    if (count_ == 0U) {
        // No live GPU allocation refers to the old absolute cursor anymore.
        // Rebase the monotonic counters to zero to recover alignment padding
        // that would otherwise be wasted after a fully retired ring cycle.
        head_absolute_ = 0U;
        tail_absolute_ = 0U;
    }
    return retired;
}

std::span<std::byte> StagingRing::view(StagingSlice slice) noexcept {
    Record* const record = find_record(slice);
    if (record == nullptr || record->committed || slice.offset > mapped_.size()
        || slice.size > mapped_.size() - slice.offset) {
        return {};
    }
    return mapped_.subspan(slice.offset, slice.size);
}

} // namespace mineshaft::render
