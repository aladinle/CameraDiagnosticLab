#pragma once
#include <opencv2/core.hpp>
#include "workbench/controls.hpp"
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

namespace workbench {
using Clock = std::chrono::steady_clock;
enum class SourceKind { Synthetic, Webcam };
const char* selected_capture_backend(SourceKind kind);
enum class SyntheticScene { MovingBars, StaticNoise, FocusChart };
const char* synthetic_scene_name(SyntheticScene scene);
struct SourceConfig {
    SourceKind kind = SourceKind::Synthetic;
    int camera_index = 0;
    std::string device_path; // Linux webcam only; empty selects /dev/video<camera_index>.
    SyntheticScene scene = SyntheticScene::MovingBars;
    double noise_sigma = 8;
    std::uint64_t seed = 12345;
    std::string expected_device_identity; // Optional GUI selection guard; legacy numeric CLI stays supported.
};
struct Frame {
    cv::Mat bgr; // Owned copy. Immutable after publication (including shallow Mat aliases).
    std::uint64_t id = 0;
    Clock::time_point captured_at; // Successful read completion, not sensor exposure.
    SourceConfig source;
    cv::Mat rgb; // Owned, packed display copy prepared on processing worker.
    std::uint64_t run_id = 0;
    Clock::time_point enqueued_at;
    Clock::time_point processing_started_at;
    Clock::time_point processed_at;
    std::uint64_t session_id = 0; // Process-local application owner, not physical device identity.
    std::shared_ptr<const ControlState> controls;
    bool measure_control_feedback = false;
    std::optional<ControlFeedback> control_feedback;
};
class CaptureSource {
public:
    virtual ~CaptureSource() = default;
    virtual void open() = 0;
    virtual cv::Mat read() = 0;
    virtual ControlList controls() {return unavailable_controls("This source does not expose controls.");}
    virtual ControlReply set_control(ControlRequest) {return {false,{}, {},"Controls unavailable for this source."};}
    virtual std::string control_backend() const {return "No control backend";}
    virtual std::string control_identity() const {return "Unknown";}
};
std::unique_ptr<CaptureSource> make_source(SourceConfig config);
cv::Mat synthetic_frame(std::uint64_t index);
cv::Mat synthetic_noise_frame(std::uint64_t index, double sigma, std::uint64_t seed);
enum class CaptureState { Stopped, Starting, Running, Stopping, Error };
const char* state_name(CaptureState state);
struct PipelineStats {
    std::uint64_t captured = 0, processed = 0;
    std::uint64_t processing_drops = 0, display_drops = 0, shutdown_discards = 0;
    std::uint64_t processing_failures = 0, display_acquired = 0, display_submitted = 0;
    std::size_t queue_depth = 0, queue_high_water = 0;
    bool processing_busy = false, display_pending = false;
    double queue_wait_ms = 0, processing_ms = 0, capture_to_processed_ms = 0;
    double display_latency_ms = 0; // Read completion -> CPU render submission, last unique frame.
};
struct CaptureStatus {
    CaptureState state = CaptureState::Stopped;
    std::string error;
    double fps = 0;
    std::shared_ptr<const Frame> latest;
    std::uint64_t run_id = 0;
    PipelineStats stats;
    std::shared_ptr<const ControlState> controls;
    std::uint64_t session_id = 0;
};
class CaptureSession {
public:
    static constexpr std::size_t queue_capacity = 3;
    // Optional processing override supports hardware-free scheduling/failure tests.
    // Must return owned packed RGB8 of input size, not mutate input, and eventually return.
    using Processor = std::function<cv::Mat(const cv::Mat&)>;
    CaptureSession();
    std::uint64_t session_id() const {return session_id_;}
    ~CaptureSession();
    CaptureSession(const CaptureSession&) = delete;
    CaptureSession& operator=(const CaptureSession&) = delete;
    // Lifecycle/display-consumer methods are serialized by the owner/UI thread.
    bool start(SourceConfig config, std::unique_ptr<CaptureSource> source = {}, Processor processor = {});
    void request_stop(); // Nonblocking; driver calls cannot be interrupted portably.
    void stop(); // Requests cancellation and joins both workers. Destructor also joins.
    bool clear_retained(); // Owner only, terminal state only; releases last-run data without restarting.
    CaptureStatus status() const;
    bool submit_control(ControlCommand command); // Capacity eight; reject newest on overflow.
    std::shared_ptr<const Frame> acquire_display_frame();
    void record_display_submission(const std::shared_ptr<const Frame>& frame);
private:
    const std::uint64_t session_id_;
    void run(SourceConfig config, std::unique_ptr<CaptureSource> source, Processor processor) noexcept;
    void process(Processor processor) noexcept;
    void fail(const std::string& error);
    void discard_queue(); // Requires mutex_.
    mutable std::mutex mutex_;
    std::condition_variable wake_;
    CaptureStatus status_;
    std::deque<std::shared_ptr<Frame>> queue_;
    std::deque<ControlCommand> control_commands_;
    bool acquisition_done_ = false;
    std::uint64_t next_run_id_ = 0;
    std::uint64_t last_submitted_id_ = 0;
    std::atomic<bool> stopping_{false};
    std::thread worker_; // Owns capture and joins its local processing thread before terminal state.
};
}
