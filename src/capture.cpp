#include "workbench/capture.hpp"
#include "workbench/processing.hpp"
#include <algorithm>
#include <stdexcept>
#include <utility>

namespace workbench {
namespace {
double milliseconds(Clock::duration duration) {
    return std::chrono::duration<double, std::milli>(duration).count();
}
}
const char* state_name(CaptureState state) {
    switch (state) {
    case CaptureState::Stopped: return "Stopped";
    case CaptureState::Starting: return "Starting";
    case CaptureState::Running: return "Running";
    case CaptureState::Stopping: return "Stopping";
    case CaptureState::Error: return "Error";
    }
    return "Unknown";
}
CaptureSession::~CaptureSession() { stop(); }
bool CaptureSession::start(SourceConfig config, std::unique_ptr<CaptureSource> source, Processor processor) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (status_.state == CaptureState::Starting || status_.state == CaptureState::Running ||
            status_.state == CaptureState::Stopping) return false;
    }
    if (worker_.joinable()) worker_.join();
    {
        std::lock_guard<std::mutex> lock(mutex_);
        stopping_ = false;
        acquisition_done_ = false;
        queue_.clear();
        status_ = {};
        status_.run_id = ++next_run_id_;
        status_.state = CaptureState::Starting;
        last_submitted_id_ = 0;
    }
    try {
        worker_ = std::thread(&CaptureSession::run, this, config, std::move(source), std::move(processor));
    } catch (const std::exception& e) {
        std::lock_guard<std::mutex> lock(mutex_);
        status_.state = CaptureState::Error;
        status_.error = e.what();
        return false;
    }
    return true;
}
void CaptureSession::discard_queue() {
    status_.stats.shutdown_discards += queue_.size();
    queue_.clear();
    status_.stats.queue_depth = 0;
}
void CaptureSession::request_stop() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        stopping_ = true;
        discard_queue();
        if (status_.state == CaptureState::Starting || status_.state == CaptureState::Running)
            status_.state = CaptureState::Stopping;
    }
    wake_.notify_all();
}
void CaptureSession::stop() {
    request_stop();
    if (worker_.joinable()) worker_.join();
}
CaptureStatus CaptureSession::status() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return status_;
}
std::shared_ptr<const Frame> CaptureSession::acquire_display_frame() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (status_.stats.display_pending) {
        status_.stats.display_pending = false;
        ++status_.stats.display_acquired;
    }
    return status_.latest;
}
void CaptureSession::record_display_submission(const std::shared_ptr<const Frame>& frame) {
    if (!frame) return;
    std::lock_guard<std::mutex> lock(mutex_);
    if (frame->run_id != status_.run_id ||
        (status_.stats.display_submitted && frame->id <= last_submitted_id_)) return;
    last_submitted_id_ = frame->id;
    ++status_.stats.display_submitted;
    status_.stats.display_latency_ms = milliseconds(Clock::now() - frame->captured_at);
}
void CaptureSession::fail(const std::string& error) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!stopping_ && status_.error.empty()) status_.error = error;
        stopping_ = true;
        discard_queue();
        // Keep Stopping until camera and processing worker have both released resources.
        status_.state = CaptureState::Stopping;
    }
    wake_.notify_all();
}
void CaptureSession::run(SourceConfig config, std::unique_ptr<CaptureSource> source, Processor processor) noexcept {
    std::thread processing_worker;
    try {
        if (!source) source = make_source(config);
        if (!processor) processor = display_rgb;
        processing_worker = std::thread(&CaptureSession::process, this, std::move(processor));
        if (!stopping_) source->open();
        auto next = Clock::now();
        auto first = next;
        std::uint64_t count = 0;
        while (!stopping_) {
            auto pixels = source->read();
            const auto now = Clock::now();
            if (stopping_) break;
            if (pixels.empty() || pixels.type() != CV_8UC3)
                throw std::runtime_error("Source returned an empty or unsupported frame (expected BGR8). Restart capture after checking the source.");
            auto frame = std::make_shared<Frame>();
            frame->bgr = pixels.clone(); // Backend storage may be reused on the next read.
            frame->id = count++;
            frame->captured_at = now;
            frame->source = config;
            {
                std::lock_guard<std::mutex> lock(mutex_);
                if (stopping_) break;
                frame->run_id = status_.run_id;
                auto& stats = status_.stats;
                ++stats.captured;
                if (queue_.size() == queue_capacity) {
                    queue_.pop_front(); // Drop oldest WAITING frame. Never overwrite in-flight data.
                    ++stats.processing_drops;
                }
                frame->enqueued_at = Clock::now();
                queue_.push_back(std::move(frame));
                stats.queue_depth = queue_.size();
                stats.queue_high_water = std::max(stats.queue_high_water, queue_.size());
                if (count == 1) first = now;
                const double elapsed = std::chrono::duration<double>(now - first).count();
                status_.fps = count > 1 && elapsed > 0 ? (count - 1) / elapsed : 0;
            }
            wake_.notify_all();
            if (config.kind == SourceKind::Synthetic) {
                next = std::max(next + std::chrono::microseconds(33333), Clock::now());
                std::unique_lock<std::mutex> lock(mutex_);
                wake_.wait_until(lock, next, [this] { return stopping_.load(); });
            }
        }
    } catch (const std::exception& e) { fail(e.what()); }
      catch (...) { fail("Unexpected capture failure. Check the source and restart capture."); }
    source.reset(); // Camera release stays on its capture thread.
    {
        std::lock_guard<std::mutex> lock(mutex_);
        acquisition_done_ = true;
    }
    wake_.notify_all();
    if (processing_worker.joinable()) processing_worker.join();
    std::lock_guard<std::mutex> lock(mutex_);
    status_.state = status_.error.empty() ? CaptureState::Stopped : CaptureState::Error;
    status_.fps = 0;
}
void CaptureSession::process(Processor processor) noexcept {
    while (true) {
        std::shared_ptr<Frame> frame;
        {
            std::unique_lock<std::mutex> lock(mutex_);
            wake_.wait(lock, [this] { return stopping_ || acquisition_done_ || !queue_.empty(); });
            if (stopping_ || (acquisition_done_ && queue_.empty())) break;
            frame = std::move(queue_.front());
            queue_.pop_front();
            status_.stats.queue_depth = queue_.size();
            status_.stats.processing_busy = true;
        }
        try {
            frame->processing_started_at = Clock::now();
            frame->rgb = processor(frame->bgr);
            if (frame->rgb.type() != CV_8UC3 || frame->rgb.size() != frame->bgr.size() || !frame->rgb.isContinuous())
                throw std::runtime_error("Processor returned unsupported display format (expected packed RGB8 of input dimensions).");
            frame->processed_at = Clock::now();
            std::lock_guard<std::mutex> lock(mutex_);
            auto& stats = status_.stats;
            stats.processing_busy = false;
            ++stats.processed;
            stats.queue_wait_ms = milliseconds(frame->processing_started_at - frame->enqueued_at);
            stats.processing_ms = milliseconds(frame->processed_at - frame->processing_started_at);
            stats.capture_to_processed_ms = milliseconds(frame->processed_at - frame->captured_at);
            if (stats.display_pending) ++stats.display_drops;
            stats.display_pending = true;
            status_.latest = std::move(frame);
            if (!stopping_) status_.state = CaptureState::Running;
        } catch (const std::exception& e) {
            {
                std::lock_guard<std::mutex> lock(mutex_);
                status_.stats.processing_busy = false;
                ++status_.stats.processing_failures;
            }
            fail(std::string("Processing failed: ") + e.what());
            break;
        } catch (...) {
            {
                std::lock_guard<std::mutex> lock(mutex_);
                status_.stats.processing_busy = false;
                ++status_.stats.processing_failures;
            }
            fail("Unexpected processing failure.");
            break;
        }
    }
}
}
