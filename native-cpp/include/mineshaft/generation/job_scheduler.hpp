#pragma once

#include "mineshaft/world/chunk_column.hpp"

#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <queue>
#include <stop_token>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

namespace mineshaft::generation {

using GenerationJobId = std::uint64_t;

enum class GenerationJobStatus : std::uint8_t {
    Queued,
    Running,
    Completed,
    Cancelled,
    Failed,
};

enum class GenerationSubmitError : std::uint8_t {
    None,
    QueueFull,
    ShuttingDown,
    InvalidJob,
    IdExhausted,
};

struct GenerationJobContext final {
    GenerationJobId id{};
    world::ChunkPos chunk{};
    world::GenerationTicket expected_ticket{};
    world::GenerationStage output_stage{world::GenerationStage::Empty};
    std::stop_token cancellation{};
    DimensionId dimension{};

    [[nodiscard]] bool stop_requested() const noexcept {
        return cancellation.stop_requested();
    }
};

struct GenerationJobSpec final {
    world::ChunkPos chunk{};
    world::GenerationTicket expected_ticket{};
    world::GenerationStage output_stage{world::GenerationStage::Empty};
    // Lower values run first. Equal priorities preserve submission order.
    std::int32_t priority{};
    std::function<void(const GenerationJobContext&)> execute;
    DimensionId dimension{};
};

struct GenerationSubmitResult final {
    GenerationJobId id{};
    GenerationSubmitError error{GenerationSubmitError::None};

    [[nodiscard]] explicit operator bool() const noexcept {
        return error == GenerationSubmitError::None && id != 0U;
    }
};

struct GenerationJobSnapshot final {
    GenerationJobId id{};
    world::ChunkPos chunk{};
    world::GenerationTicket expected_ticket{};
    world::GenerationStage output_stage{world::GenerationStage::Empty};
    std::int32_t priority{};
    GenerationJobStatus status{GenerationJobStatus::Queued};
    std::string error_message;
    DimensionId dimension{};
};

// Bounded priority worker queue for CPU generation tasks. The scheduler owns
// task lifetimes and cooperative cancellation only; callbacks must validate
// their expected ChunkColumn revision before publishing results and must obey
// the SubChunkPool's single-writer ownership contract. Call shutdown from a
// non-worker thread; callbacks must cooperate with stop requests. Terminal
// records are retained until forget(), so callers must bound that retention.
class GenerationJobScheduler final {
public:
    GenerationJobScheduler(std::size_t worker_count, std::size_t queue_capacity);
    ~GenerationJobScheduler();

    GenerationJobScheduler(const GenerationJobScheduler&) = delete;
    GenerationJobScheduler& operator=(const GenerationJobScheduler&) = delete;
    GenerationJobScheduler(GenerationJobScheduler&&) = delete;
    GenerationJobScheduler& operator=(GenerationJobScheduler&&) = delete;

    [[nodiscard]] GenerationSubmitResult submit(GenerationJobSpec spec);
    [[nodiscard]] bool cancel(GenerationJobId id);
    [[nodiscard]] std::size_t cancel_chunk_revision(
        DimensionId dimension, world::ChunkPos chunk, std::uint64_t stale_revision);

    [[nodiscard]] std::optional<GenerationJobSnapshot> snapshot(GenerationJobId id) const;
    [[nodiscard]] std::optional<GenerationJobSnapshot> wait(GenerationJobId id);
    [[nodiscard]] bool wait_for(GenerationJobId id, std::chrono::milliseconds timeout);
    void wait_idle();

    // Finished records remain inspectable until explicitly forgotten.
    [[nodiscard]] bool forget(GenerationJobId id);
    void shutdown();

    [[nodiscard]] std::size_t worker_count() const noexcept { return worker_count_; }
    [[nodiscard]] std::size_t queue_capacity() const noexcept { return queue_capacity_; }
    [[nodiscard]] std::size_t queued_count() const;
    [[nodiscard]] std::size_t active_count() const;

private:
    struct JobState;
    struct QueueEntry final {
        std::int32_t priority{};
        GenerationJobId id{};
    };
    struct QueueLater final {
        [[nodiscard]] bool operator()(const QueueEntry& lhs,
                                      const QueueEntry& rhs) const noexcept {
            if (lhs.priority != rhs.priority) return lhs.priority > rhs.priority;
            return lhs.id > rhs.id;
        }
    };

    [[nodiscard]] static bool terminal(GenerationJobStatus status) noexcept;
    [[nodiscard]] static GenerationJobSnapshot make_snapshot(const JobState& state);
    void worker_loop(std::stop_token worker_stop);
    void remove_queued_entries_locked(const std::vector<GenerationJobId>& ids);

    const std::size_t worker_count_;
    const std::size_t queue_capacity_;
    mutable std::mutex mutex_;
    std::mutex shutdown_mutex_;
    std::condition_variable_any work_available_;
    std::condition_variable state_changed_;
    std::priority_queue<QueueEntry, std::vector<QueueEntry>, QueueLater> queue_;
    std::unordered_map<GenerationJobId, std::shared_ptr<JobState>> jobs_;
    std::vector<std::jthread> workers_;
    GenerationJobId next_id_{1U};
    std::size_t queued_count_{};
    std::size_t active_count_{};
    bool shutting_down_{};
};

} // namespace mineshaft::generation
