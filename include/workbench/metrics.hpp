#pragma once
#include <opencv2/core.hpp>
#include <array>
#include <cstdint>
#include <optional>
#include <string>
namespace workbench {
struct ImageMetrics {
    cv::Rect roi;
    std::uint64_t pixels = 0;
    std::array<std::uint64_t,256> histogram{};
    double mean = 0, spatial_stddev = 0, minimum = 0, maximum = 0;
    double shadow_percent = 0, highlight_percent = 0;
    double laplacian_variance = 0;
};
// BGR8 -> OpenCV grayscale code values. ROI must lie fully inside the input.
ImageMetrics analyze_image(const cv::Mat& bgr, std::optional<cv::Rect> roi = {});
struct TemporalNoiseResult {
    int samples = 0;
    static constexpr int target = 32;
    bool complete = false;
    double rms_dn = 0; // sqrt(mean per-pixel sample variance), not spatial variation.
    std::uint64_t run_id = 0, first_frame = 0, last_frame = 0;
    cv::Rect roi;
    std::string error;
};
class TemporalNoise {
public:
    void reset();
    void add(const cv::Mat& bgr, cv::Rect roi, std::uint64_t run_id, std::uint64_t frame_id);
    void cancel(const std::string& reason);
    const TemporalNoiseResult& result() const { return result_; }
private:
    TemporalNoiseResult result_;
    cv::Size image_size_;
    cv::Mat mean_, m2_;
};
}
