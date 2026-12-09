#include "workbench/processing.hpp"
#include <opencv2/imgproc.hpp>
#include <stdexcept>
namespace workbench {
cv::Mat display_rgb(const cv::Mat& bgr) {
    if (bgr.empty() || bgr.type() != CV_8UC3)
        throw std::runtime_error("Display conversion requires a nonempty BGR8 image.");
    cv::Mat rgb;
    cv::cvtColor(bgr, rgb, cv::COLOR_BGR2RGB);
    return rgb.isContinuous() ? rgb : rgb.clone();
}
}
