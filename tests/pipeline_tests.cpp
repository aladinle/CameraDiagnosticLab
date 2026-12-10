#include "workbench/capture.hpp"
#include "workbench/processing.hpp"
#include <algorithm>
#include <atomic>
#include <functional>
#include <iostream>
#include <stdexcept>
#include <vector>
#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#include <psapi.h>
#endif
using namespace workbench;
using namespace std::chrono_literals;
namespace {
void require(bool condition, const char* message) { if (!condition) throw std::runtime_error(message); }
CaptureStatus until(CaptureSession& session, const std::function<bool(const CaptureStatus&)>& predicate) {
    const auto deadline = Clock::now() + 4s;
    while (Clock::now() < deadline) {
        auto s = session.status();
        if (predicate(s)) return s;
        std::this_thread::sleep_for(1ms);
    }
    throw std::runtime_error("Pipeline test timed out");
}
void accounting(const CaptureStatus& s) {
    const auto& p = s.stats;
    require(p.queue_depth <= CaptureSession::queue_capacity, "Queue exceeded capacity");
    require(p.queue_high_water <= CaptureSession::queue_capacity, "Queue high-water exceeded capacity");
    require(p.captured == p.processed + p.processing_drops + p.shutdown_discards + p.processing_failures +
        p.queue_depth + (p.processing_busy ? 1 : 0), "Capture accounting mismatch");
    require(p.processed == p.display_drops + p.display_acquired + (p.display_pending ? 1 : 0), "Display accounting mismatch");
}
struct Gate {
    std::mutex mutex;
    std::condition_variable cv;
    bool released = false;
    void release() { { std::lock_guard<std::mutex> lock(mutex); released = true; } cv.notify_all(); }
    void wait() {
        std::unique_lock<std::mutex> lock(mutex);
        if (!cv.wait_for(lock, 5s, [this] { return released; })) throw std::runtime_error("Test gate timeout");
    }
};
struct SourceEvidence {
    std::atomic<int> destroyed{0};
    std::thread::id opened_on, read_on, destroyed_on;
};
class TestSource final : public CaptureSource {
    std::shared_ptr<SourceEvidence> evidence_;
    int count_ = 0, limit_;
    std::shared_ptr<Gate> end_, after_first_;
public:
    TestSource(std::shared_ptr<SourceEvidence> evidence, int limit = 1000000, std::shared_ptr<Gate> end = {}, std::shared_ptr<Gate> after_first = {})
        : evidence_(std::move(evidence)), limit_(limit), end_(std::move(end)), after_first_(std::move(after_first)) {}
    ~TestSource() override { evidence_->destroyed_on = std::this_thread::get_id(); ++evidence_->destroyed; }
    void open() override { evidence_->opened_on = std::this_thread::get_id(); }
    cv::Mat read() override {
        evidence_->read_on = std::this_thread::get_id();
        if (count_ == 1 && after_first_) after_first_->wait();
        if (count_ == limit_) {
            if (end_) end_->wait();
            throw std::runtime_error("Injected test disconnect");
        }
        return cv::Mat(5,7,CV_8UC3, cv::Scalar(count_++, 2, 3));
    }
};
void queue_and_display() {
    auto end = std::make_shared<Gate>();
    auto processing = std::make_shared<Gate>();
    auto entered = std::make_shared<Gate>();
    auto evidence = std::make_shared<SourceEvidence>();
    std::mutex ids_mutex;
    std::vector<int> ids;
    CaptureSession session;
    session.start({}, std::make_unique<TestSource>(evidence, 8, end, entered), [&](const cv::Mat& input) {
        const int id = input.at<cv::Vec3b>(0,0)[0];
        if (id == 0) { entered->release(); processing->wait(); }
        { std::lock_guard<std::mutex> lock(ids_mutex); ids.push_back(id); }
        return display_rgb(input);
    });
    auto full = until(session, [](const auto& s) { return s.stats.captured == 8; });
    accounting(full);
    require(full.stats.processing_busy && full.stats.queue_depth == 3 && full.stats.processing_drops == 4,
        "Full queue must evict four oldest waiting frames");
    processing->release();
    auto completed = until(session, [](const auto& s) { return s.stats.processed == 4; });
    accounting(completed);
    { std::lock_guard<std::mutex> lock(ids_mutex); require(ids == std::vector<int>({0,5,6,7}), "Drop-oldest order"); }
    require(completed.stats.display_drops == 3 && completed.stats.display_acquired == 0, "Unobserved display replacements counted");
    auto frame = session.acquire_display_frame();
    require(frame && frame->id == 7 && frame->enqueued_at >= frame->captured_at && frame->processing_started_at >= frame->enqueued_at &&
        frame->processed_at >= frame->processing_started_at, "Frame timestamps/order");
    session.record_display_submission(frame);
    session.record_display_submission(frame);
    session.acquire_display_frame(); // Repeated polls must not count twice.
    auto displayed = session.status();
    accounting(displayed);
    require(displayed.stats.display_acquired == 1 && displayed.stats.display_submitted == 1, "Unique display accounting");
    require(displayed.stats.display_latency_ms >= displayed.stats.capture_to_processed_ms, "Display timestamp boundary");
    session.request_stop(); end->release(); session.stop();
    require(session.status().state == CaptureState::Stopped, "Intentional stop suppresses in-flight read exception");
    accounting(session.status());
    require(evidence->destroyed == 1 && evidence->opened_on == evidence->read_on &&
        evidence->opened_on == evidence->destroyed_on && evidence->opened_on != std::this_thread::get_id(), "Source lifetime/thread affinity");
    const auto old_run = frame->run_id;
    session.start({});
    auto fresh = until(session, [](const auto& s) { return s.latest != nullptr; });
    require(fresh.run_id > old_run && fresh.latest->run_id == fresh.run_id, "New run identity");
    session.record_display_submission(frame);
    require(session.status().stats.display_submitted == 0, "Stale display acknowledgement rejected");
    session.stop();
}
void stop_with_backlog() {
    auto end = std::make_shared<Gate>();
    auto processing = std::make_shared<Gate>();
    auto entered = std::make_shared<Gate>();
    auto evidence = std::make_shared<SourceEvidence>();
    CaptureSession session;
    session.start({}, std::make_unique<TestSource>(evidence, 5, end, entered), [processing, entered](const auto& input) {
        entered->release(); processing->wait(); return display_rgb(input);
    });
    auto full = until(session, [](const auto& s) { return s.stats.captured == 5; });
    require(full.stats.processing_busy && full.stats.queue_depth == 3, "Stop backlog setup");
    const auto start = Clock::now();
    session.request_stop();
    require(Clock::now() - start < 200ms, "Stop request unexpectedly blocked");
    require(session.status().state == CaptureState::Stopping && session.status().stats.shutdown_discards == 3,
        "Stop must discard queue and wait for workers");
    end->release(); processing->release(); session.stop();
    auto done = session.status(); accounting(done);
    require(done.state == CaptureState::Stopped && !done.stats.processing_busy && done.stats.queue_depth == 0, "Stop cleanup");
}
void recovery_and_cleanup() {
    CaptureSession session;
    auto evidence = std::make_shared<SourceEvidence>();
    session.start({}, std::make_unique<TestSource>(evidence, 2));
    auto error = until(session, [](const auto& s) { return s.state == CaptureState::Error; });
    require(error.error.find("Injected test disconnect") != std::string::npos && error.stats.captured == 2,
        "Returned disconnect must surface error");
    accounting(error);
    require(evidence->destroyed == 1 && error.stats.queue_depth == 0 && !error.stats.processing_busy, "Error releases resources before terminal state");
    // Recover directly from Error, without a prior stop/join call.
    session.start({});
    auto restored = until(session, [](const auto& s) { return s.latest != nullptr; });
    require(restored.error.empty() && restored.run_id > error.run_id, "Manual restart recovery");
    std::weak_ptr<const Frame> old = restored.latest;
    restored.latest.reset(); session.stop();
    session.start({}, {}, [](const cv::Mat&) -> cv::Mat { throw std::runtime_error("Injected processing exception"); });
    auto failed = until(session, [](const auto& s) { return s.state == CaptureState::Error; });
    require(failed.stats.processing_failures == 1 && failed.error.find("Processing failed") != std::string::npos, "Processing error surfaced");
    accounting(failed);
    require(old.expired(), "Old run frame leaked after restart");
    session.start({}, {}, [](const cv::Mat&) { return cv::Mat(1,1,CV_8UC1); });
    until(session, [](const auto& s) { return s.state == CaptureState::Error; });
    session.stop();
    for (int i = 0; i < 50; ++i) {
        auto tracked = std::make_shared<SourceEvidence>();
        session.start({}, std::make_unique<TestSource>(tracked));
        until(session, [](const auto& s) { return s.latest != nullptr; });
        session.stop();
        accounting(session.status());
        require(tracked->destroyed == 1, "Repeated open/close leaked source");
    }
}
struct Resources { std::size_t private_bytes = 0; unsigned long handles = 0; };
Resources resources() {
#ifdef _WIN32
    PROCESS_MEMORY_COUNTERS_EX memory{};
    memory.cb = sizeof(memory);
    DWORD handles = 0;
    if (!GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&memory), sizeof(memory)) ||
        !GetProcessHandleCount(GetCurrentProcess(), &handles)) throw std::runtime_error("Cannot sample process resources");
    return {memory.PrivateUsage, handles};
#else
    return {}; // Structural bounds still run; native resource sampling implemented for Windows only.
#endif
}
void soak(int seconds) {
    require(seconds >= 1 && seconds <= 600, "Soak seconds must be 1..600");
    CaptureSession session;
    // Warm the actual synthetic/conversion pipeline and thread/allocator caches before measuring.
    for (int i = 0; i < 5; ++i) {
        session.start({}); until(session, [](const auto& s) { return s.stats.processed >= 3; }); session.stop();
    }
    auto baseline = resources(), peak = baseline;
    auto peak_joined_handles = baseline.handles;
    std::size_t max_depth = 0;
    std::uint64_t captured = 0, runs = 0;
    const auto deadline = Clock::now() + std::chrono::seconds(seconds);
    while (Clock::now() < deadline) {
        session.start({});
        const auto run_deadline = std::min(deadline, Clock::now() + 250ms);
        do {
            auto s = session.status(); accounting(s);
            max_depth = std::max(max_depth, s.stats.queue_high_water);
            auto frame = session.acquire_display_frame();
            if (frame) session.record_display_submission(frame); // Headless simulated UI consumer, no graphics.
            auto sample = resources();
            peak.private_bytes = std::max(peak.private_bytes, sample.private_bytes);
            peak.handles = std::max(peak.handles, sample.handles);
            std::this_thread::sleep_for(5ms);
        } while (Clock::now() < run_deadline);
        session.stop(); accounting(session.status());
        peak_joined_handles = std::max(peak_joined_handles, resources().handles);
        captured += session.status().stats.captured;
        ++runs;
    }
    const auto final = resources();
    std::cout << "SOAK opencv_threads=" << cv::getNumThreads() << " seconds=" << seconds << " runs=" << runs << " captured=" << captured
        << " max_queue=" << max_depth;
#ifdef _WIN32
    std::cout << " private_bytes(base/peak/final)=" << baseline.private_bytes << '/' << peak.private_bytes << '/' << final.private_bytes
        << " handles(base/peak/final)=" << baseline.handles << '/' << peak.handles << '/' << final.handles
        << " max_joined_handles=" << peak_joined_handles << '\n';
#else
    (void)final;
    std::cout << " resource_sampling=unavailable (lifecycle/accounting only; no memory/fd stability claim)\n";
#endif
    require(captured > 0, "Soak produced no frames");
#ifdef _WIN32
    require(peak.private_bytes <= baseline.private_bytes + 32 * 1024 * 1024, "Private memory growth exceeded 32 MiB warmed allowance");
    require(peak_joined_handles <= baseline.handles + 2 && final.handles <= baseline.handles + 2, "Joined handle growth exceeded warmed allowance");
#endif
}
}
int main(int argc, char** argv) {
    try {
        cv::setNumThreads(1); // Match application policy before starting any workers.
        if (argc == 3 && std::string(argv[1]) == "--soak-seconds") { soak(std::stoi(argv[2])); }
        else if (argc == 1) { queue_and_display(); stop_with_backlog(); recovery_and_cleanup(); }
        else throw std::runtime_error("Usage: pipeline_tests [--soak-seconds 1..600]");
        std::cout << "PASS: pipeline verification\n";
        return 0;
    } catch (const std::exception& e) { std::cerr << "FAIL: " << e.what() << '\n'; return 1; }
}
