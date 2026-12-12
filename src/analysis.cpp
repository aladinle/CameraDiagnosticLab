#include "workbench/analysis.hpp"
#include "workbench/processing.hpp"
#include <stdexcept>
namespace workbench {
AnalysisSession::AnalysisSession() : worker_(&AnalysisSession::run, this) {}
AnalysisSession::~AnalysisSession() {
    { std::lock_guard<std::mutex> lock(mutex_); stopping_ = true; pending_.reset(); }
    wake_.notify_one();
    worker_.join();
}
void AnalysisSession::submit(AnalysisRequest request) {
    if (!request.frame) throw std::invalid_argument("No frame to analyze.");
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (pending_) ++status_.replaced_requests;
        pending_ = std::move(request);
    }
    wake_.notify_one();
}
AnalysisStatus AnalysisSession::status() const { std::lock_guard<std::mutex> lock(mutex_); return status_; }
void AnalysisSession::run() {
    TemporalNoise noise;
    std::uint64_t noise_request = 0;
    std::uint64_t context_id = 0;
    std::shared_ptr<const ControlState> noise_controls;
    std::shared_ptr<const Frame> cached_reference;
    std::optional<cv::Rect> cached_roi;
    std::optional<ImageMetrics> cached_metrics;
    while (true) {
        AnalysisRequest request;
        {
            std::unique_lock<std::mutex> lock(mutex_);
            wake_.wait(lock, [this] { return stopping_ || pending_.has_value(); });
            if (stopping_) return;
            request = std::move(*pending_); pending_.reset(); status_.busy = true;
        }
        auto result = std::make_shared<AnalysisResult>();
        result->request = request;
        if (request.noise_request != noise_request || request.context_id != context_id) {
            noise.reset();noise_controls.reset(); noise_request = request.noise_request;
            context_id=request.context_id;
        }
        try {
            result->metrics = analyze_image(request.frame->bgr, request.roi);
            if(request.software_white_balance) {
                auto balanced=gray_world_white_balance(request.frame->bgr,result->metrics->roi);
                auto rgb=display_rgb(balanced.bgr);
                auto metrics=analyze_image(balanced.bgr,result->metrics->roi);
                // Publish derived fields only after every calculation succeeds.
                result->white_balance=std::move(balanced);
                result->white_balance_rgb=std::move(rgb);
                result->white_balance_metrics=std::move(metrics);
            }
            if(noise_request && !noise.result().samples) noise_controls=request.frame->controls;
            if(noise_request && noise.result().samples && !noise.result().complete) {
                bool changed=static_cast<bool>(noise_controls)!=static_cast<bool>(request.frame->controls);
                if(noise_controls && request.frame->controls) {
                    changed=changed || noise_controls->revision!=request.frame->controls->revision || noise_controls->device_identity!=request.frame->controls->device_identity;
                    for(std::size_t i=0;i<control_count;++i)
                        changed=changed || noise_controls->values[i].reported!=request.frame->controls->values[i].reported ||
                            noise_controls->values[i].reported_auto!=request.frame->controls->values[i].reported_auto;
                }
                if(changed) noise.cancel("Noise measurement canceled: camera control revision/readback changed.");
            }
            if (noise_request && !request.static_scene_confirmed) noise.cancel("Noise measurement canceled: static-scene confirmation required.");
            if (noise_request) noise.add(request.frame->bgr, result->metrics->roi,
                request.frame->run_id, request.frame->id);
        } catch (const std::exception& e) {
            result->error = e.what();
            if (noise_request) noise.cancel("Noise measurement canceled: invalid image or ROI.");
        }
        result->noise = noise.result();result->noise_controls=noise_controls;
        if (request.reference) {
            try {
                if (request.reference != cached_reference || request.roi != cached_roi || !cached_metrics) {
                    cached_reference = request.reference; cached_roi = request.roi;
                    cached_metrics = analyze_image(request.reference->bgr, request.roi);
                }
                result->reference_metrics = cached_metrics;
            } catch (const std::exception& e) { cached_metrics.reset(); result->reference_error = e.what(); }
        } else { cached_reference.reset(); cached_metrics.reset(); }
        {
            std::lock_guard<std::mutex> lock(mutex_);
            status_.latest = std::move(result); status_.busy = false;
        }
    }
}
}
