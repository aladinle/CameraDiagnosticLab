#pragma once
#include "workbench/capture.hpp"
#include "workbench/metrics.hpp"
#include <optional>
namespace workbench {
struct AnalysisRequest {
    std::shared_ptr<const Frame> frame, reference;
    std::optional<cv::Rect> roi;
    std::uint64_t noise_request = 0; // Increment to start a new 32-frame measurement.
    bool static_scene_confirmed = false;
};
struct AnalysisResult {
    AnalysisRequest request;
    std::optional<ImageMetrics> metrics, reference_metrics;
    TemporalNoiseResult noise;
    std::string error, reference_error;
};
struct AnalysisStatus {
    std::shared_ptr<const AnalysisResult> latest;
    std::uint64_t replaced_requests = 0;
    bool busy = false;
};
class AnalysisSession {
public:
    AnalysisSession();
    ~AnalysisSession();
    AnalysisSession(const AnalysisSession&) = delete;
    AnalysisSession& operator=(const AnalysisSession&) = delete;
    void submit(AnalysisRequest request);
    AnalysisStatus status() const;
private:
    void run();
    mutable std::mutex mutex_;
    std::condition_variable wake_;
    std::optional<AnalysisRequest> pending_;
    bool stopping_ = false;
    AnalysisStatus status_;
    std::thread worker_;
};
}
