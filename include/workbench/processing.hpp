#pragma once
#include <opencv2/core.hpp>
namespace workbench {
// Produces a tightly packed, owned RGB8 buffer for graphics upload; no OpenGL dependency.
cv::Mat display_rgb(const cv::Mat& bgr);
}
