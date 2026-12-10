#include "workbench/white_balance.hpp"
#include <opencv2/imgproc.hpp>
#include <algorithm>
#include <stdexcept>
namespace workbench {
SoftwareWhiteBalance gray_world_white_balance(const cv::Mat& bgr,cv::Rect roi) {
    if(bgr.empty() || bgr.type()!=CV_8UC3 || roi.x<0 || roi.y<0 || roi.width<=0 || roi.height<=0 ||
        roi.width>bgr.cols || roi.height>bgr.rows || roi.x>bgr.cols-roi.width || roi.y>bgr.rows-roi.height)
        throw std::invalid_argument("Software WB requires BGR8 and a valid ROI.");
    const auto means=cv::mean(bgr(roi));
    const double target=(means[0]+means[1]+means[2])/3;
    SoftwareWhiteBalance result;
    for(int c=0;c<3;++c) result.gains_bgr[c]=std::clamp(target/std::max(means[c],1.0),.25,4.0);
    cv::Mat values;bgr.convertTo(values,CV_32F);
    cv::multiply(values,cv::Scalar(result.gains_bgr[0],result.gains_bgr[1],result.gains_bgr[2]),values);
    values.convertTo(result.bgr,CV_8U);
    return result;
}
}
