#include "workbench/capture.hpp"
#include "workbench/processing.hpp"
#include "workbench/metrics.hpp"
#include "workbench/experiments.hpp"
#include <cmath>
#include <algorithm>
#include <stdexcept>
#include <utility>

namespace workbench {
namespace {
std::atomic<std::uint64_t> next_session_id{0};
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
CaptureSession::CaptureSession() : session_id_(++next_session_id) {status_.session_id=session_id_;}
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
        control_commands_.clear();
        status_ = {};
        status_.session_id=session_id_;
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
        control_commands_.clear();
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
bool CaptureSession::clear_retained() {
    {std::lock_guard<std::mutex> lock(mutex_);
        if(status_.state==CaptureState::Starting || status_.state==CaptureState::Running || status_.state==CaptureState::Stopping)return false;
    }
    if(worker_.joinable())worker_.join(); // Terminal state is published after source release/processing join.
    std::lock_guard<std::mutex> lock(mutex_);status_={};status_.session_id=session_id_;return true;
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
    if (frame->session_id != session_id_ || frame->run_id != status_.run_id ||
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
bool CaptureSession::submit_control(ControlCommand command) {
    if(command.kind!=ControlCommandKind::Set && command.kind!=ControlCommandKind::StartAutoExposure &&
        command.kind!=ControlCommandKind::StartFocusSweep && command.kind!=ControlCommandKind::Cancel) return false;
    if(!std::isfinite(command.request.value) || !std::isfinite(command.target)) return false;
    try {control_index(command.request.id);} catch(const std::invalid_argument&) {return false;}
    std::lock_guard<std::mutex> lock(mutex_);
    if(status_.state!=CaptureState::Running || control_commands_.size()>=8) return false;
    control_commands_.push_back(command);
    return true;
}
void CaptureSession::run(SourceConfig config, std::unique_ptr<CaptureSource> source, Processor processor) noexcept {
    std::thread processing_worker;
    ControlState controls;
    Experiment experiment;
    std::uint64_t count=0;
    const auto started=Clock::now();
    auto publish=[&] {
        auto snapshot=std::make_shared<const ControlState>(controls);
        std::lock_guard<std::mutex> lock(mutex_);status_.controls=snapshot;
        return snapshot;
    };
    auto refresh=[&] {
        auto previous=controls.values;
        try {controls.values=source->controls();}
        catch(const std::exception& e) {controls.values=unavailable_controls(std::string("Control discovery/read failed: ")+e.what());}
        for(std::size_t i=0;i<control_count;++i) {
            auto& c=controls.values[i];
            if(!std::isfinite(c.minimum) || !std::isfinite(c.maximum) || !std::isfinite(c.step) || c.step<=0 || c.minimum>c.maximum ||
                (c.reported && !std::isfinite(*c.reported))) {
                c.supported=false;c.reported.reset();c.reason="Control backend returned invalid numeric metadata.";
            }
            controls.values[i].requested=previous[i].requested;
            controls.values[i].requested_auto=previous[i].requested_auto;
            controls.values[i].last_set_accepted=previous[i].last_set_accepted;
        }
    };
    auto history=[&](ControlRequest request,ControlReply reply,std::optional<ControlFeedback> feedback) {
        if(controls.history.size()==120) {controls.history.pop_front();++controls.dropped_history;}
        controls.history.push_back({milliseconds(Clock::now()-started),count,request,std::move(reply),feedback});
    };
    auto apply=[&](ControlRequest request,std::optional<ControlFeedback> feedback) {
        ControlReply reply;
        try {
            const auto index=control_index(request.id);
            if(!valid_control_request(controls.values[index],request)) reply.message="Unsupported control/mode or invalid finite range/step value.";
            else reply=source->set_control(request);
            if(reply.reported && !std::isfinite(*reply.reported)) reply.reported.reset();
            refresh();
            auto& c=controls.values[index];
            c.requested=request.value;c.requested_auto=request.automatic;c.last_set_accepted=reply.accepted;
            if(reply.reported) c.reported=reply.reported;
            if(reply.reported_auto) c.reported_auto=reply.reported_auto;
            if(reply.accepted) ++controls.revision;
        } catch(const std::exception& e) {reply={false,{}, {},std::string("Control request failed: ")+e.what()};}
        if(!reply.accepted) controls.error=reply.message;else controls.error.clear();
        history(request,reply,feedback);
        return reply;
    };
    auto cancel=[&](const std::string& reason) {
        if(auto restore=experiment.cancel(reason,Clock::now())) {
            const auto reply=apply(*restore,{});experiment.applied(*restore,reply,Clock::now());
        }
        controls.experiment=experiment.status();
    };
    auto experiment_action=[&](const std::optional<ControlRequest>& action,std::optional<ControlFeedback> feedback) {
        if(action) {
            const auto reply=apply(*action,feedback);experiment.applied(*action,reply,Clock::now());
            if(!reply.accepted) cancel("Experiment request failed; restoring initial focus if needed.");
        }
        controls.experiment=experiment.status();
    };
    try {
        if (!source) source = make_source(config);
        if (!processor) processor = display_rgb;
        processing_worker = std::thread(&CaptureSession::process, this, std::move(processor));
        if (!stopping_) source->open();
        if(!stopping_) {
            controls.initialized=true;controls.backend=source->control_backend();controls.device_identity=source->control_identity();
            refresh();publish();
        }
        auto next = Clock::now();
        auto first = next;
        while (!stopping_) {
            refresh();
            std::deque<ControlCommand> commands;
            std::shared_ptr<const Frame> feedback_frame;
            {
                std::lock_guard<std::mutex> lock(mutex_);
                commands.swap(control_commands_);feedback_frame=status_.latest;
            }
            for(const auto& command:commands) {
                if(stopping_) break;
                if(command.kind==ControlCommandKind::Cancel) cancel("Experiment canceled by user; last AE exposure retained.");
                else if(command.kind==ControlCommandKind::Set) {
                    if(experiment.status().active) cancel("Experiment canceled by manual control request.");
                    apply(command.request,{});
                } else {
                    if(experiment.status().active) cancel("Previous experiment canceled before new experiment.");
                    experiment_action(experiment.start(command,controls.values,Clock::now()),{});
                }
            }
            if(experiment.status().active) {
                experiment_action(experiment.timeout(Clock::now()),{});
                if(feedback_frame && feedback_frame->control_feedback && feedback_frame->controls &&
                    feedback_frame->controls->revision==controls.revision) {
                    const auto id=experiment.status().kind==ExperimentKind::FocusSweep ? ControlId::Focus : ControlId::Exposure;
                    const auto index=control_index(id);
                    if(feedback_frame->controls->values[index].reported==controls.values[index].reported)
                        experiment_action(experiment.observe(*feedback_frame->control_feedback,feedback_frame->id,controls.values,Clock::now()),feedback_frame->control_feedback);
                }
            }
            controls.experiment=experiment.status();
            const auto evidence=publish();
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
            frame->session_id=session_id_;
            frame->controls=evidence;
            frame->measure_control_feedback=experiment.status().active;
            {
                std::lock_guard<std::mutex> lock(mutex_);
                if (stopping_) break;
                frame->run_id = status_.run_id;
                auto& stats = status_.stats;
                if (queue_.size() == queue_capacity) {
                    queue_.pop_front();
                    ++stats.processing_drops;
                }
                frame->enqueued_at = Clock::now();
                queue_.push_back(std::move(frame));
                ++stats.captured;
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
    if(source && controls.initialized) {
        try {
            if(experiment.status().active) cancel("Capture stopping; canceling experiment.");
            publish();
        } catch(...) {} // Existing capture error remains; destruction must still join/release.
    }
    source.reset();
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
            if(frame->measure_control_feedback) {
                const auto metrics=analyze_image(frame->bgr);
                frame->control_feedback=ControlFeedback{metrics.mean,metrics.laplacian_variance};
            }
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
