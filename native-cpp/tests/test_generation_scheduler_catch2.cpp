#include <catch2/catch_test_macros.hpp>

#include "mineshaft/generation/job_scheduler.hpp"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <future>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <vector>

using namespace mineshaft::generation;
using namespace mineshaft::world;
using namespace std::chrono_literals;

namespace {
GenerationJobSpec make_job(ChunkPos chunk, std::int32_t priority,
                           std::function<void(const GenerationJobContext&)> execute,
                           std::uint64_t revision = 1U, mineshaft::DimensionId dimension = 0U) {
    GenerationJobSpec spec{chunk, {revision, GenerationStage::Empty}, GenerationStage::StructureStarts,
                           priority, std::move(execute)};
    spec.dimension = dimension;
    return spec;
}
}

TEST_CASE("Generation scheduler validates capacity and stage contracts", "[generation][scheduler]") {
    CHECK_THROWS_AS((GenerationJobScheduler{0U, 1U}), std::invalid_argument);
    CHECK_THROWS_AS((GenerationJobScheduler{1U, 0U}), std::invalid_argument);

    GenerationJobScheduler scheduler{1U, 2U};
    auto no_callback = make_job({0, 0}, 0, {});
    CHECK(scheduler.submit(std::move(no_callback)).error == GenerationSubmitError::InvalidJob);
    auto skipped_stage = make_job({0, 0}, 0, [](const auto&) {});
    skipped_stage.output_stage = GenerationStage::Noise;
    CHECK(scheduler.submit(std::move(skipped_stage)).error == GenerationSubmitError::InvalidJob);
}

TEST_CASE("Generation scheduler dispatches ascending priority with FIFO ties", "[generation][scheduler]") {
    GenerationJobScheduler scheduler{1U, 8U};
    std::promise<void> first_started;
    std::promise<void> release_first;
    auto release = release_first.get_future().share();
    std::mutex result_mutex;
    std::vector<int> order;

    auto blocker = make_job({99, 99}, 0, [&](const GenerationJobContext&) {
        first_started.set_value();
        release.wait();
    });
    const auto first = scheduler.submit(std::move(blocker));
    REQUIRE(first);
    REQUIRE(first_started.get_future().wait_for(2s) == std::future_status::ready);

    const auto append = [&](int value) {
        return [&, value](const GenerationJobContext&) {
            std::lock_guard lock{result_mutex};
            order.push_back(value);
        };
    };
    const auto later = scheduler.submit(make_job({1, 0}, 20, append(2)));
    const auto urgent = scheduler.submit(make_job({2, 0}, -10, append(1)));
    const auto tied = scheduler.submit(make_job({3, 0}, 20, append(3)));
    REQUIRE(later);
    REQUIRE(urgent);
    REQUIRE(tied);
    release_first.set_value();
    REQUIRE(scheduler.wait(later.id)->status == GenerationJobStatus::Completed);
    REQUIRE(scheduler.wait(urgent.id)->status == GenerationJobStatus::Completed);
    REQUIRE(scheduler.wait(tied.id)->status == GenerationJobStatus::Completed);
    CHECK((order == std::vector<int>{1, 2, 3}));
}

TEST_CASE("Generation scheduler bounds queued work without counting a running worker", "[generation][scheduler]") {
    GenerationJobScheduler scheduler{1U, 2U};
    std::promise<void> started;
    std::promise<void> release;
    auto release_future = release.get_future().share();
    const auto running = scheduler.submit(make_job({0, 0}, 0, [&](const auto&) {
        started.set_value();
        release_future.wait();
    }));
    REQUIRE(running);
    REQUIRE(started.get_future().wait_for(2s) == std::future_status::ready);

    const auto queued_a = scheduler.submit(make_job({1, 0}, 1, [](const auto&) {}));
    const auto queued_b = scheduler.submit(make_job({2, 0}, 2, [](const auto&) {}));
    const auto full = scheduler.submit(make_job({3, 0}, 3, [](const auto&) {}));
    REQUIRE(queued_a);
    REQUIRE(queued_b);
    CHECK(full.error == GenerationSubmitError::QueueFull);
    CHECK(scheduler.queued_count() == 2U);
    CHECK(scheduler.cancel(queued_a.id));
    const auto replacement = scheduler.submit(make_job({4, 0}, 4, [](const auto&) {}));
    REQUIRE(replacement);
    CHECK(scheduler.queued_count() == 2U);
    release.set_value();
    scheduler.wait_idle();
    CHECK(scheduler.active_count() == 0U);
}

TEST_CASE("Queued generation jobs can be cancelled by job or stale chunk revision", "[generation][scheduler]") {
    GenerationJobScheduler scheduler{1U, 8U};
    std::promise<void> started;
    std::promise<void> release;
    auto release_future = release.get_future().share();
    const auto blocker = scheduler.submit(make_job({99, 99}, 0, [&](const auto&) {
        started.set_value();
        release_future.wait();
    }));
    REQUIRE(blocker);
    REQUIRE(started.get_future().wait_for(2s) == std::future_status::ready);

    std::atomic<int> ran{};
    const auto by_id = scheduler.submit(make_job({5, 6}, 1, [&](const auto&) { ++ran; }, 7U));
    const auto by_revision = scheduler.submit(make_job({5, 6}, 2, [&](const auto&) { ++ran; }, 7U));
    const auto keep = scheduler.submit(make_job({5, 6}, 3, [&](const auto&) { ++ran; }, 8U));
    REQUIRE(by_id);
    REQUIRE(by_revision);
    REQUIRE(keep);
    CHECK(scheduler.cancel(by_id.id));
    CHECK_FALSE(scheduler.cancel(by_id.id));
    CHECK(scheduler.cancel_chunk_revision(mineshaft::DimensionId{0U}, {5, 6}, 7U) == 1U);
    CHECK(scheduler.cancel_chunk_revision(mineshaft::DimensionId{0U}, {5, 6}, 7U) == 0U);
    CHECK(scheduler.snapshot(by_id.id)->status == GenerationJobStatus::Cancelled);
    CHECK(scheduler.snapshot(by_revision.id)->status == GenerationJobStatus::Cancelled);
    release.set_value();
    CHECK(scheduler.wait(keep.id)->status == GenerationJobStatus::Completed);
    CHECK(ran.load() == 1);
}

TEST_CASE("Running generation jobs observe cooperative cancellation", "[generation][scheduler]") {
    GenerationJobScheduler scheduler{1U, 4U};
    std::promise<void> started;
    std::atomic<bool> saw_cancel{};
    const auto job = scheduler.submit(make_job({1, 2}, 0, [&](const GenerationJobContext& context) {
        started.set_value();
        while (!context.stop_requested()) std::this_thread::yield();
        saw_cancel.store(true);
    }));
    REQUIRE(job);
    REQUIRE(started.get_future().wait_for(2s) == std::future_status::ready);
    CHECK(scheduler.cancel(job.id));
    REQUIRE(scheduler.wait_for(job.id, 2s));
    CHECK(scheduler.snapshot(job.id)->status == GenerationJobStatus::Cancelled);
    CHECK(saw_cancel.load());
}


TEST_CASE("Generation cancellation callbacks can safely inspect scheduler state", "[generation][scheduler][concurrency]") {
    GenerationJobScheduler scheduler{1U, 2U};
    std::promise<void> started;
    std::atomic<bool> callback_inspected_state{};
    const auto job = scheduler.submit(make_job({12, -4}, 0, [&](const GenerationJobContext& context) {
        std::stop_callback on_cancel{context.cancellation, [&] {
            const auto current = scheduler.snapshot(context.id);
            callback_inspected_state.store(current.has_value()
                && current->status == GenerationJobStatus::Running);
        }};
        started.set_value();
        while (!context.stop_requested()) std::this_thread::yield();
    }));
    REQUIRE(job);
    REQUIRE(started.get_future().wait_for(2s) == std::future_status::ready);
    CHECK(scheduler.cancel(job.id));
    REQUIRE(scheduler.wait_for(job.id, 2s));
    CHECK(callback_inspected_state.load());
}

TEST_CASE("Revision cancellation is isolated by dimension", "[generation][scheduler][revision]") {
    GenerationJobScheduler scheduler{1U, 8U};
    std::promise<void> blocker_started;
    std::promise<void> release_blocker;
    auto release = release_blocker.get_future().share();
    const auto blocker = scheduler.submit(make_job({99, 99}, 0, [&](const auto&) {
        blocker_started.set_value();
        release.wait();
    }));
    REQUIRE(blocker);
    REQUIRE(blocker_started.get_future().wait_for(2s) == std::future_status::ready);
    std::atomic<int> dimension_one_runs{};
    const auto dimension_zero = scheduler.submit(make_job({5, 6}, 1, [](const auto&) {}, 7U, 0U));
    const auto dimension_one = scheduler.submit(make_job({5, 6}, 2,
        [&](const auto&) { ++dimension_one_runs; }, 7U, 1U));
    REQUIRE(dimension_zero);
    REQUIRE(dimension_one);
    CHECK(scheduler.cancel_chunk_revision(mineshaft::DimensionId{0U}, {5, 6}, 7U) == 1U);
    release_blocker.set_value();
    REQUIRE(scheduler.wait_for(dimension_one.id, 2s));
    CHECK(scheduler.snapshot(dimension_zero.id)->status == GenerationJobStatus::Cancelled);
    CHECK(scheduler.snapshot(dimension_one.id)->status == GenerationJobStatus::Completed);
    CHECK(dimension_one_runs.load() == 1);
}

TEST_CASE("Generation scheduler captures exceptions as failed job state", "[generation][scheduler]") {
    GenerationJobScheduler scheduler{1U, 2U};
    const auto job = scheduler.submit(make_job({0, 1}, 0, [](const auto&) {
        throw std::runtime_error("terrain stage failed");
    }));
    REQUIRE(job);
    const auto result = scheduler.wait(job.id);
    REQUIRE(result.has_value());
    CHECK(result->status == GenerationJobStatus::Failed);
    CHECK(result->error_message == "terrain stage failed");
}

TEST_CASE("Generation scheduler retains terminal records until explicitly forgotten", "[generation][scheduler]") {
    GenerationJobScheduler scheduler{1U, 2U};
    const auto job = scheduler.submit(make_job({-3, 4}, 0, [](const auto&) {}));
    REQUIRE(job);
    REQUIRE(scheduler.wait(job.id)->status == GenerationJobStatus::Completed);
    CHECK_FALSE(scheduler.forget(0U));
    CHECK(scheduler.forget(job.id));
    CHECK_FALSE(scheduler.snapshot(job.id).has_value());
}

TEST_CASE("Generation scheduler shutdown cancels queued and cooperative running jobs", "[generation][scheduler]") {
    GenerationJobScheduler scheduler{1U, 4U};
    std::promise<void> started;
    const auto running = scheduler.submit(make_job({0, 0}, 0, [&](const GenerationJobContext& context) {
        started.set_value();
        while (!context.stop_requested()) std::this_thread::yield();
    }));
    REQUIRE(running);
    REQUIRE(started.get_future().wait_for(2s) == std::future_status::ready);
    const auto queued = scheduler.submit(make_job({1, 1}, 1, [](const auto&) {}));
    REQUIRE(queued);
    scheduler.shutdown();
    CHECK(scheduler.snapshot(running.id)->status == GenerationJobStatus::Cancelled);
    CHECK(scheduler.snapshot(queued.id)->status == GenerationJobStatus::Cancelled);
    CHECK(scheduler.submit(make_job({2, 2}, 0, [](const auto&) {})).error
          == GenerationSubmitError::ShuttingDown);
}
