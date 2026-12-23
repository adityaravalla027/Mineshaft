#include <catch2/catch_test_macros.hpp>
#include "mineshaft/core/world_origin.hpp"
#include "mineshaft/render/staging_ring.hpp"

#include <array>
#include <cmath>
#include <cstddef>
#include <limits>

using namespace mineshaft;
using namespace mineshaft::core;
using namespace mineshaft::render;

TEST_CASE("World origin rebases only after its hysteresis threshold", "[origin]") {
    WorldOriginRebaser origin;
    auto result = origin.update({191.0, 0.0, 0.0});
    REQUIRE(result.valid);
    CHECK_FALSE(result.changed);
    result = origin.update({193.0, 0.0, 0.0});
    REQUIRE(result.valid);
    CHECK(result.changed);
    CHECK(result.origin_delta.x == 256.0);
    CHECK(origin.origin_blocks()[0] == 256);
}

TEST_CASE("World origin rounds positive and negative coordinates to a 256-block grid", "[origin]") {
    WorldOriginRebaser positive;
    REQUIRE(positive.update({10'001.0, 0.0, 0.0}).changed);
    CHECK(positive.origin_blocks()[0] == 9'984);
    Vec3f relative{};
    REQUIRE(positive.to_render_relative({10'001.0, 4.0, -2.0}, relative));
    CHECK(relative.x == 17.0F);
    CHECK(relative.y == 4.0F);

    WorldOriginRebaser negative;
    REQUIRE(negative.update({-10'001.0, 0.0, 0.0}).changed);
    CHECK(negative.origin_blocks()[0] == -9'984);
    REQUIRE(negative.to_render_relative({-10'001.0, 0.0, 0.0}, relative));
    CHECK(relative.x == -17.0F);
}

TEST_CASE("World origin rejects non-finite and inexactly huge camera coordinates", "[origin]") {
    WorldOriginRebaser origin;
    CHECK_FALSE(origin.update({std::numeric_limits<double>::infinity(), 0.0, 0.0}).valid);
    CHECK_FALSE(origin.update({kMaxExactWorldBlockCoordinate, 0.0, 0.0}).valid);
    Vec3f relative{};
    CHECK_FALSE(origin.to_render_relative({0.0, std::numeric_limits<double>::quiet_NaN(), 0.0}, relative));
}

TEST_CASE("Staging ring aligns allocations and exposes only reserved slices", "[staging]") {
    alignas(256) std::array<std::byte, 1024> memory{};
    StagingRing ring{memory};
    REQUIRE(ring.valid());
    const auto allocation = ring.reserve(100U, 256U);
    REQUIRE(static_cast<bool>(allocation));
    CHECK(allocation.slice.offset == 0U);
    CHECK(ring.view(allocation.slice).size() == 100U);
    CHECK(ring.view({allocation.slice.sequence + 100U, allocation.slice.offset, allocation.slice.size}).empty());
}

TEST_CASE("Staging ring does not overwrite GPU-live bytes before timeline retirement", "[staging]") {
    alignas(256) std::array<std::byte, 1024> memory{};
    StagingRing ring{memory};
    const auto first = ring.reserve(700U, 16U);
    REQUIRE(static_cast<bool>(first));
    REQUIRE(ring.commit(first.slice, 5U) == StagingError::None);
    CHECK(ring.reserve(400U, 16U).error == StagingError::OutOfSpace);
    CHECK(ring.retire(4U) == 0U);
    CHECK(ring.retire(5U) == 1U);
    CHECK(ring.free_bytes() == 1024U);
}

TEST_CASE("Staging ring wraps contiguously and preserves timeline order", "[staging]") {
    alignas(256) std::array<std::byte, 1024> memory{};
    StagingRing ring{memory};
    const auto first = ring.reserve(700U, 4U);
    REQUIRE(static_cast<bool>(first));
    REQUIRE(ring.commit(first.slice, 10U) == StagingError::None);
    REQUIRE(ring.retire(10U) == 1U);
    const auto wrapped = ring.reserve(400U, 4U);
    REQUIRE(static_cast<bool>(wrapped));
    CHECK(wrapped.slice.offset == 0U);
    const auto next = ring.reserve(300U, 4U);
    REQUIRE(static_cast<bool>(next));
    CHECK(next.slice.offset == 400U);
    CHECK(ring.commit(wrapped.slice, 12U) == StagingError::None);
    CHECK(ring.commit(next.slice, 11U) == StagingError::TimelineValueOutOfOrder);
    CHECK(ring.commit(next.slice, 12U) == StagingError::None);
    CHECK(ring.retire(11U) == 0U);
    CHECK(ring.retire(12U) == 2U);
}

TEST_CASE("Staging ring validates size, alignment, stale slices and queue capacity", "[staging]") {
    alignas(256) std::array<std::byte, 2048> memory{};
    StagingRing ring{memory};
    CHECK(ring.reserve(0U, 4U).error == StagingError::InvalidSize);
    CHECK(ring.reserve(8U, 3U).error == StagingError::InvalidAlignment);
    const auto a = ring.reserve(4U, 4U);
    REQUIRE(static_cast<bool>(a));
    REQUIRE(ring.commit(a.slice, 1U) == StagingError::None);
    CHECK(ring.commit(a.slice, 1U) == StagingError::InvalidOrStaleSlice);
    CHECK(ring.retire(1U) == 1U);
    CHECK(ring.commit(a.slice, 1U) == StagingError::InvalidOrStaleSlice);

    alignas(256) std::array<std::byte, 4096> queue_memory{};
    StagingRing queue_ring{queue_memory};
    for (std::size_t i = 0U; i < StagingRing::kMaxInFlightAllocations; ++i) {
        const auto item = queue_ring.reserve(1U, 1U);
        REQUIRE(static_cast<bool>(item));
    }
    CHECK(queue_ring.reserve(1U, 1U).error == StagingError::RecordQueueFull);
}

TEST_CASE("An empty staging ring reclaims alignment padding from completed cycles", "[staging]") {
    alignas(256) std::array<std::byte, 1024> memory{};
    StagingRing ring{memory};
    const auto first = ring.reserve(700U, 4U);
    REQUIRE(static_cast<bool>(first));
    REQUIRE(ring.commit(first.slice, 1U) == StagingError::None);
    REQUIRE(ring.retire(1U) == 1U);
    const auto full = ring.reserve(1024U, 256U);
    REQUIRE(static_cast<bool>(full));
    CHECK(full.slice.offset == 0U);
}

TEST_CASE("Staging ring allows rollback only for the most recent uncommitted slice", "[staging]") {
    alignas(256) std::array<std::byte, 1024> memory{};
    StagingRing ring{memory};
    const auto first = ring.reserve(128U, 16U);
    const auto second = ring.reserve(256U, 16U);
    REQUIRE(static_cast<bool>(first));
    REQUIRE(static_cast<bool>(second));
    CHECK(ring.cancel(first.slice) == StagingError::NotMostRecentReservation);
    CHECK(ring.cancel(second.slice) == StagingError::None);
    CHECK(ring.cancel(second.slice) == StagingError::InvalidOrStaleSlice);
    CHECK(ring.view(first.slice).size() == 128U);
    CHECK(ring.commit(first.slice, 1U) == StagingError::None);
    CHECK(ring.view(first.slice).empty());
    CHECK(ring.retire(1U) == 1U);
}
