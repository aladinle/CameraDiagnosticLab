#include "workbench/capture.hpp"
#include "workbench/processing.hpp"
#include <algorithm>
#include <cmath>
#include <opencv2/imgproc.hpp>
#include <opencv2/videoio.hpp>
#include <stdexcept>
#include <utility>

namespace workbench {
cv::Mat synthetic_frame(std::uint64_t index) {
    cv::Mat image(480, 640, CV_8UC3);
    const cv::Scalar bars[] = {{255,255,255},{0,255,255},{255,255,0},{0,255,0},
                               {255,0,255},{0,0,255},{255,0,0},{24,24,24}};
    for (int x = 0; x < image.cols; ++x)
        image.col(x).setTo(bars[x / 80]);
    const int x = static_cast<int>((index * 4) % 560);
    cv::rectangle(image, cv::Rect(x, 290, 80, 80), cv::Scalar(0,0,0), -1);
    cv::rectangle(image, cv::Rect(0, 0, 640, 70), cv::Scalar(24,24,24), -1);
    cv::putText(image, "SYNTHETIC | frame " + std::to_string(index), {16,44},
                cv::FONT_HERSHEY_SIMPLEX, 0.8, {255,255,255}, 2);
    return image;
}
cv::Mat synthetic_noise_frame(std::uint64_t index, double sigma, std::uint64_t seed) {
    if (!std::isfinite(sigma) || sigma < 0 || sigma > 32)
        throw std::invalid_argument("Synthetic noise sigma must be finite and in 0..32 DN.");
    cv::Mat gray, values(480,640,CV_32F);
    cv::RNG rng((seed ^ (index * 0x9e3779b97f4a7c15ULL)) | 1ULL);
    rng.fill(values, cv::RNG::NORMAL, 128.0, sigma);
    values.convertTo(gray, CV_8U);
    cv::Mat bgr; cv::cvtColor(gray, bgr, cv::COLOR_GRAY2BGR);
    return bgr; // No changing text overlay inside the measurement scene.
}
namespace {
class SyntheticSource final : public CaptureSource {
    std::uint64_t index_ = 0;
    SourceConfig config_;
public:
    explicit SyntheticSource(SourceConfig config) : config_(config) {}
    void open() override { index_ = 0; }
    cv::Mat read() override {
        const auto index = index_++;
        return config_.scene == SyntheticScene::StaticNoise ?
            synthetic_noise_frame(index, config_.noise_sigma, config_.seed) : synthetic_frame(index);
    }
};
class WebcamSource final : public CaptureSource {
    int index_;
    cv::VideoCapture camera_; // Created, accessed, and released on capture worker.
public:
    explicit WebcamSource(int index) : index_(index) {}
    void open() override {
        if (index_ < 0) throw std::runtime_error("Camera index must be zero or greater.");
#ifdef _WIN32
        const int backend = cv::CAP_DSHOW;
#else
        const int backend = cv::CAP_ANY;
#endif
        if (!camera_.open(index_, backend))
            throw std::runtime_error("Cannot open webcam " + std::to_string(index_) +
                ". Check index, Windows camera privacy permissions, connection, and other camera apps.");
    }
    cv::Mat read() override {
        cv::Mat image;
        if (!camera_.read(image) || image.empty())
            throw std::runtime_error("Webcam returned no frame. Check connection and restart capture.");
        if (image.type() != CV_8UC3)
            throw std::runtime_error("Unsupported webcam format: expected 8-bit BGR with 3 channels.");
        return image;
    }
};
}
std::unique_ptr<CaptureSource> make_source(SourceConfig config) {
    if (config.kind == SourceKind::Synthetic) return std::make_unique<SyntheticSource>(config);
    return std::make_unique<WebcamSource>(config.camera_index);
}
}
