#include "mineshaft/generation/job_scheduler.hpp"

#include <algorithm>
#include <exception>
#include <stdexcept>
#include <utility>

namespace mineshaft::generation {

struct GenerationJobScheduler::JobState final {
    explicit JobState(GenerationJobSpec job_spec) : spec(std::move(job_spec)) {}

    GenerationJobSpec spec;
    std::stop_source cancellation;
    GenerationJobStatus status{GenerationJobStatus::Queued};
    bool cancellation_requested{};
    std::string error_message;
};

GenerationJobScheduler::GenerationJobScheduler(std::size_t worker_count,
                                               std::size_t queue_capacity)
    : worker_count_(worker_count), queue_capacity_(queue_capacity) {
    if (worker_count == 0U || queue_capacity == 0U) {
        throw std::invalid_argument("generation scheduler requires workers and queue capacity");
    }

    workers_.reserve(worker_count);
    try {
        for (std::size_t index = 0U; index < worker_count; ++index) {
            workers_.emplace_back([this](std::stop_token stop) { worker_loop(stop); });
        }
    } catch (...) {
        {
            std::lock_guard lock{mutex_};
            shutting_down_ = true;
        }
        for (auto& worker : workers_) worker.request_stop();
        work_available_.notify_all();
        workers_.clear();
        throw;
    }
}

GenerationJobScheduler::~GenerationJobScheduler() {
    shutdown();
}

bool GenerationJobScheduler::terminal(GenerationJobStatus status) noexcept {
    return status == GenerationJobStatus::Completed
        || status == GenerationJobStatus::Cancelled
        || status == GenerationJobStatus::Failed;
}

GenerationJobSnapshot GenerationJobScheduler::make_snapshot(const JobState& state) {
    return {
        0U,
        state.spec.chunk,
        state.spec.expected_ticket,
        state.spec.output_stage,
        state.spec.priority,
        state.status,
        state.error_message,
        state.spec.dimension,
    };
}

GenerationSubmitResult GenerationJobScheduler::submit(GenerationJobSpec spec) {
    std::lock_guard lock{mutex_};
    if (shutting_down_) return {0U, GenerationSubmitError::ShuttingDown};

    const auto current_stage = static_cast<std::uint8_t>(spec.expected_ticket.completed_stage);
    const auto output_stage = static_cast<std::uint8_t>(spec.output_stage);
    if (!spec.execute || spec.expected_ticket.revision == 0U
        || spec.expected_ticket.revision > world::kChunkColumnMaxRevision
        || current_stage >= static_cast<std::uint8_t>(world::GenerationStage::Full)
        || output_stage != static_cast<std::uint8_t>(current_stage + 1U)) {
        return {0U, GenerationSubmitError::InvalidJob};
    }

    if (queued_count_ >= queue_capacity_) return {0U, GenerationSubmitError::QueueFull};
    if (next_id_ == 0U || next_id_ == UINT64_MAX) {
        return {0U, GenerationSubmitError::IdExhausted};
    }

    const GenerationJobId id = next_id_++;
    auto state = std::make_shared<JobState>(std::move(spec));
    jobs_.emplace(id, std::move(state));
    queue_.push({jobs_.at(id)->spec.priority, id});
    ++queued_count_;
    ++active_count_;
    work_available_.notify_one();
    return {id, GenerationSubmitError::None};
}

bool GenerationJobScheduler::cancel(GenerationJobId id) {
    std::shared_ptr<JobState> state;
    {
        std::lock_guard lock{mutex_};
        const auto found = jobs_.find(id);
        if (found == jobs_.end() || terminal(found->second->status)
            || found->second->cancellation_requested) {
            return false;
        }

        state = found->second;
        state->cancellation_requested = true;
        if (state->status == GenerationJobStatus::Queued) {
            state->status = GenerationJobStatus::Cancelled;
            --queued_count_;
            --active_count_;
            remove_queued_entries_locked({id});
            state_changed_.notify_all();
        }
    }
    // Stop callbacks execute synchronously; never invoke user callbacks while
    // holding the scheduler mutex (they may inspect scheduler state).
    state->cancellation.request_stop();
    return true;
}

std::size_t GenerationJobScheduler::cancel_chunk_revision(
    DimensionId dimension, world::ChunkPos chunk, std::uint64_t stale_revision) {
    if (stale_revision == 0U) return 0U;
    std::vector<std::shared_ptr<JobState>> to_stop;
    std::vector<GenerationJobId> queued_ids;
    {
        std::lock_guard lock{mutex_};
        for (auto& [id, state_ptr] : jobs_) {
            auto& state = *state_ptr;
            if (state.spec.dimension != dimension
                || state.spec.chunk.x != chunk.x || state.spec.chunk.z != chunk.z
                || state.spec.expected_ticket.revision != stale_revision
                || terminal(state.status) || state.cancellation_requested) {
                continue;
            }
            state.cancellation_requested = true;
            to_stop.push_back(state_ptr);
            if (state.status == GenerationJobStatus::Queued) {
                state.status = GenerationJobStatus::Cancelled;
                --queued_count_;
                --active_count_;
                queued_ids.push_back(id);
            }
        }
        if (!queued_ids.empty()) remove_queued_entries_locked(queued_ids);
        if (!to_stop.empty()) state_changed_.notify_all();
    }
    for (const auto& state : to_stop) state->cancellation.request_stop();
    return to_stop.size();
}

std::optional<GenerationJobSnapshot> GenerationJobScheduler::snapshot(
    GenerationJobId id) const {
    std::lock_guard lock{mutex_};
    const auto found = jobs_.find(id);
    if (found == jobs_.end()) return std::nullopt;
    auto result = make_snapshot(*found->second);
    result.id = id;
    return result;
}

std::optional<GenerationJobSnapshot> GenerationJobScheduler::wait(GenerationJobId id) {
    std::unique_lock lock{mutex_};
    const auto found = jobs_.find(id);
    if (found == jobs_.end()) return std::nullopt;
    const std::shared_ptr<JobState> state = found->second;
    state_changed_.wait(lock, [&] { return terminal(state->status); });
    auto result = make_snapshot(*state);
    result.id = id;
    return result;
}

bool GenerationJobScheduler::wait_for(GenerationJobId id,
                                      std::chrono::milliseconds timeout) {
    std::unique_lock lock{mutex_};
    const auto found = jobs_.find(id);
    if (found == jobs_.end()) return false;
    const std::shared_ptr<JobState> state = found->second;
    return state_changed_.wait_for(lock, timeout, [&] { return terminal(state->status); });
}

void GenerationJobScheduler::wait_idle() {
    std::unique_lock lock{mutex_};
    state_changed_.wait(lock, [&] { return active_count_ == 0U; });
}

bool GenerationJobScheduler::forget(GenerationJobId id) {
    std::lock_guard lock{mutex_};
    const auto found = jobs_.find(id);
    if (found == jobs_.end() || !terminal(found->second->status)) return false;
    jobs_.erase(found);
    return true;
}

void GenerationJobScheduler::shutdown() {
    std::lock_guard shutdown_lock{shutdown_mutex_};
    std::vector<std::shared_ptr<JobState>> to_stop;
    {
        std::lock_guard lock{mutex_};
        if (shutting_down_) return;
        shutting_down_ = true;
        for (auto& [id, state_ptr] : jobs_) {
            (void)id;
            auto& state = *state_ptr;
            if (terminal(state.status) || state.cancellation_requested) continue;
            state.cancellation_requested = true;
            to_stop.push_back(state_ptr);
            if (state.status == GenerationJobStatus::Queued) {
                state.status = GenerationJobStatus::Cancelled;
                --active_count_;
            }
        }
        queued_count_ = 0U;
        while (!queue_.empty()) queue_.pop();
        state_changed_.notify_all();
    }
    for (const auto& state : to_stop) state->cancellation.request_stop();
    for (auto& worker : workers_) worker.request_stop();
    work_available_.notify_all();
    workers_.clear(); // jthread joins after all running callbacks return.
}

std::size_t GenerationJobScheduler::queued_count() const {
    std::lock_guard lock{mutex_};
    return queued_count_;
}

std::size_t GenerationJobScheduler::active_count() const {
    std::lock_guard lock{mutex_};
    return active_count_;
}


void GenerationJobScheduler::remove_queued_entries_locked(
    const std::vector<GenerationJobId>& ids) {
    if (ids.empty() || queue_.empty()) return;
    std::vector<QueueEntry> retained;
    retained.reserve(queue_.size());
    while (!queue_.empty()) {
        const QueueEntry entry = queue_.top();
        queue_.pop();
        if (std::find(ids.begin(), ids.end(), entry.id) == ids.end()) {
            retained.push_back(entry);
        }
    }
    for (const QueueEntry& entry : retained) queue_.push(entry);
}

void GenerationJobScheduler::worker_loop(std::stop_token worker_stop) {
    for (;;) {
        std::shared_ptr<JobState> job;
        GenerationJobId id{};
        {
            std::unique_lock lock{mutex_};
            work_available_.wait(lock, worker_stop, [&] {
                return shutting_down_ || !queue_.empty();
            });
            if ((shutting_down_ || worker_stop.stop_requested()) && queue_.empty()) return;

            while (!queue_.empty()) {
                const QueueEntry entry = queue_.top();
                queue_.pop();
                const auto found = jobs_.find(entry.id);
                if (found == jobs_.end() || found->second->status != GenerationJobStatus::Queued) {
                    continue; // cancelled queued job: stale priority-queue entry
                }
                job = found->second;
                id = entry.id;
                --queued_count_;
                job->status = GenerationJobStatus::Running;
                break;
            }
            if (!job) {
                if (shutting_down_ || worker_stop.stop_requested()) return;
                continue;
            }
        }

        std::string error_message;
        try {
            const GenerationJobContext context{
                id,
                job->spec.chunk,
                job->spec.expected_ticket,
                job->spec.output_stage,
                job->cancellation.get_token(),
                job->spec.dimension,
            };
            job->spec.execute(context);
        } catch (const std::exception& error) {
            error_message = error.what();
        } catch (...) {
            error_message = "generation task threw a non-standard exception";
        }

        // Release user captures before taking the scheduler mutex.
        job->spec.execute = {};
        {
            std::lock_guard lock{mutex_};
            job->error_message = std::move(error_message);
            if (job->cancellation_requested || job->cancellation.stop_requested()) {
                job->status = GenerationJobStatus::Cancelled;
            } else if (!job->error_message.empty()) {
                job->status = GenerationJobStatus::Failed;
            } else {
                job->status = GenerationJobStatus::Completed;
            }
            --active_count_;
            state_changed_.notify_all();
        }
    }
}

} // namespace mineshaft::generation
