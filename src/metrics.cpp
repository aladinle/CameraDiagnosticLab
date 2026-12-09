#include "workbench/metrics.hpp"
#include <opencv2/imgproc.hpp>
#include <cmath>
#include <algorithm>
#include <stdexcept>
namespace workbench {
namespace {
cv::Mat gray_roi(const cv::Mat& bgr, cv::Rect roi) {
    if (bgr.empty() || bgr.type() != CV_8UC3) throw std::invalid_argument("Analysis requires a nonempty BGR8 image.");
    // Subtraction avoids signed overflow when validating user-provided rectangle extents.
    if (roi.x < 0 || roi.y < 0 || roi.width <= 0 || roi.height <= 0 ||
        roi.width > bgr.cols || roi.height > bgr.rows ||
        roi.x > bgr.cols - roi.width || roi.y > bgr.rows - roi.height)
        throw std::invalid_argument("ROI must have positive dimensions and fit inside the image.");
    cv::Mat gray;
    cv::cvtColor(bgr(roi), gray, cv::COLOR_BGR2GRAY);
    return gray;
}
}
ImageMetrics analyze_image(const cv::Mat& bgr, std::optional<cv::Rect> requested) {
    ImageMetrics result;
    result.roi = requested.value_or(cv::Rect(0,0,bgr.cols,bgr.rows));
    const auto gray = gray_roi(bgr, result.roi);
    result.pixels = static_cast<std::uint64_t>(gray.total());
    std::uint64_t shadows = 0, highlights = 0;
    for (int y = 0; y < gray.rows; ++y) {
        const auto* row = gray.ptr<unsigned char>(y);
        for (int x = 0; x < gray.cols; ++x) {
            const auto value = row[x];
            ++result.histogram[value];
            if (value <= 5) ++shadows;
            if (value >= 250) ++highlights;
        }
    }
    cv::Scalar mean, deviation;
    cv::meanStdDev(gray, mean, deviation);
    result.mean = mean[0]; result.spatial_stddev = deviation[0];
    cv::minMaxLoc(gray, &result.minimum, &result.maximum);
    result.shadow_percent = 100.0 * static_cast<double>(shadows) / static_cast<double>(result.pixels);
    result.highlight_percent = 100.0 * static_cast<double>(highlights) / static_cast<double>(result.pixels);
    cv::Mat laplacian;
    // ksize=1: four-neighbor discrete Laplacian, ROI-isolated reflect101 boundaries.
    cv::Laplacian(gray, laplacian, CV_64F, 1, 1, 0, cv::BORDER_REFLECT_101);
    cv::meanStdDev(laplacian, mean, deviation);
    result.laplacian_variance = deviation[0] * deviation[0];
    return result;
}
void TemporalNoise::reset() { result_ = {}; mean_.release(); m2_.release(); image_size_ = {}; }
void TemporalNoise::cancel(const std::string& reason) {
    result_.complete = false;
    result_.error = reason;
    mean_.release(); m2_.release();
}
void TemporalNoise::add(const cv::Mat& bgr, cv::Rect roi, std::uint64_t run_id, std::uint64_t frame_id) {
    if (!result_.error.empty()) return;
    if (result_.samples && (result_.roi != roi || result_.run_id != run_id || bgr.size() != image_size_)) {
        cancel("Noise measurement canceled: source run, dimensions, or ROI changed."); return;
    }
    if (result_.complete || (result_.samples && frame_id <= result_.last_frame)) return;
    const auto gray = gray_roi(bgr, roi);
    cv::Mat value; gray.convertTo(value, CV_64F);
    if (!result_.samples) {
        result_.run_id = run_id; result_.roi = roi; result_.first_frame = frame_id;
        image_size_ = bgr.size(); mean_ = value.clone(); m2_ = cv::Mat::zeros(value.size(), CV_64F);
    }
    ++result_.samples; result_.last_frame = frame_id;
    const cv::Mat delta = value - mean_;
    mean_ += delta / result_.samples;
    m2_ += delta.mul(value - mean_);
    if (result_.samples > 1)
        result_.rms_dn = std::sqrt(std::max(0.0, cv::mean(m2_)[0] / (result_.samples - 1)));
    if (result_.samples == TemporalNoiseResult::target) {
        result_.complete = true;
        mean_.release(); m2_.release();
    }
}
}
