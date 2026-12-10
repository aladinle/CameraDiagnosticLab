#pragma once
#include <opencv2/core.hpp>
#include <array>
namespace workbench {
struct SoftwareWhiteBalance {
    cv::Mat bgr;
    std::array<double,3> gains_bgr{1,1,1};
};
// Gray-world channel scaling on decoded pixels; not ISP tuning or physical WB control.
SoftwareWhiteBalance gray_world_white_balance(const cv::Mat& bgr, cv::Rect roi);
}
