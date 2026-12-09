#include "workbench/analysis.hpp"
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
        if (request.noise_request != noise_request) {
            noise.reset(); noise_request = request.noise_request;
        }
        try {
            result->metrics = analyze_image(request.frame->bgr, request.roi);
            if (noise_request && !request.static_scene_confirmed) noise.cancel("Noise measurement canceled: static-scene confirmation required.");
            if (noise_request) noise.add(request.frame->bgr, result->metrics->roi,
                request.frame->run_id, request.frame->id);
        } catch (const std::exception& e) {
            result->error = e.what();
            if (noise_request) noise.cancel("Noise measurement canceled: invalid image or ROI.");
        }
        result->noise = noise.result();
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
