#include "workbench/capture.hpp"
#include "workbench/camera_devices.hpp"
#ifdef _WIN32
#include <set>
#include <shared_mutex>
#endif
#include "workbench/processing.hpp"
#include <algorithm>
#include <cmath>
#include <opencv2/imgproc.hpp>
#include <opencv2/videoio.hpp>
#include <stdexcept>
#include <utility>

namespace workbench {
const char* selected_capture_backend(SourceKind kind) {
    if(kind==SourceKind::Synthetic)return "synthetic_model";
#ifdef _WIN32
    return "opencv_dshow";
#elif defined(__linux__)
    return "opencv_v4l2";
#else
    return "unavailable";
#endif
}
const char* synthetic_scene_name(SyntheticScene scene) {
    switch(scene) {case SyntheticScene::MovingBars:return "moving_bars";case SyntheticScene::StaticNoise:return "static_gray_noise";case SyntheticScene::FocusChart:return "static_focus_chart";}
    return "unknown";
}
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
#ifdef _WIN32
// Pinned OpenCV DSHOW uses a process-global videoInput singleton. Its setup/close
// writes shared fields also read by retrieval. Distinct reads may overlap; lifecycle
// must exclude all reads. A wedged backend call can therefore delay other lifecycle work.
std::shared_mutex dshow_backend_mutex;
std::set<int> dshow_reserved_indices;
#endif
class SyntheticSource final : public CaptureSource {
    std::uint64_t index_ = 0;
    SourceConfig config_;
    ControlList controls_;
public:
    explicit SyntheticSource(SourceConfig config) : config_(config),controls_(unavailable_controls("Simulated controls")) {
        const double lo[]={-8,1,2500,0},hi[]={0,4,7500,10},step[]={.25,.1,100,1},initial[]={-4,1,5000,5};
        const char* units[]={"simulated log2 exposure", "simulated gain factor", "simulated Kelvin", "simulated lens position"};
        for(std::size_t i=0;i<controls_.size();++i) {
            auto& c=controls_[i];c.supported=c.manual_supported=c.simulated=true;
            c.log2_exposure=i==0;
            c.minimum=lo[i];c.maximum=hi[i];c.step=step[i];c.default_value=initial[i];c.reported=initial[i];
            c.reported_auto=false;c.units=units[i];c.reason="SIMULATED actuator; no physical exposure/ISP/lens behavior.";
        }
    }
    void open() override { index_ = 0; }
    cv::Mat read() override {
        const auto index = index_++;
        cv::Mat image=config_.scene == SyntheticScene::StaticNoise ?
            synthetic_noise_frame(index, config_.noise_sigma, config_.seed) : synthetic_frame(config_.scene==SyntheticScene::FocusChart ? 0 : index);
        if(config_.scene==SyntheticScene::FocusChart) {
            cv::rectangle(image,{0,0,640,70},cv::Scalar(24,24,24),-1);
            cv::putText(image,"SYNTHETIC FOCUS CHART",{16,44},cv::FONT_HERSHEY_SIMPLEX,.8,{255,255,255},2);
            for(int y=0;y<12;++y) for(int x=0;x<20;++x)
                cv::rectangle(image,{100+x*20,100+y*20,20,20},cv::Scalar::all((x+y)%2 ? 220 : 30),-1);
        }
        const double exposure=*controls_[0].reported,gain=*controls_[1].reported,temp=*controls_[2].reported,focus=*controls_[3].reported;
        if(exposure!=-4 || gain!=1 || temp!=5000) {
            cv::Mat values;image.convertTo(values,CV_32F,std::exp2(exposure+4)*gain);
            const double cast=(temp-5000)/10000;
            cv::multiply(values,cv::Scalar(1+cast,1,1-cast),values);
            values.convertTo(image,CV_8U);
        }
        if(focus!=5) cv::GaussianBlur(image,image,cv::Size(0,0),std::abs(focus-5)*.65);
        return image;
    }
    ControlList controls() override {return controls_;}
    ControlReply set_control(ControlRequest request) override {
        auto& c=controls_[control_index(request.id)];
        if(!valid_control_request(c,request)) return {false,c.reported,c.reported_auto,"Invalid simulated control request; backend auto unsupported."};
        c.reported=request.value;c.reported_auto=false;
        return {true,c.reported,false,"SIMULATED actuator accepted; not hardware behavior."};
    }
    std::string control_backend() const override {return "SIMULATED exposure/gain/color/lens model";}
    std::string control_identity() const override {return "Deterministic synthetic source; no camera hardware";}

};
class WebcamSource final : public CaptureSource {
    SourceConfig config_;
    cv::VideoCapture camera_; // Created, accessed, and released on capture worker.
    std::unique_ptr<NativeControls> controls_;
#ifdef _WIN32
    bool reserved_=false;
#endif
public:
    explicit WebcamSource(SourceConfig config) : config_(std::move(config)) {}
    ~WebcamSource() override {
#ifdef _WIN32
        std::unique_lock<std::shared_mutex> lock(dshow_backend_mutex);
#endif
        camera_.release();controls_.reset();
#ifdef _WIN32
        if(reserved_)dshow_reserved_indices.erase(config_.camera_index);
#endif
    }
    void open() override {
        if (config_.camera_index < 0) throw std::runtime_error("Camera index must be zero or greater.");
#ifdef _WIN32
        std::unique_lock<std::shared_mutex> lock(dshow_backend_mutex);
        if(!config_.device_path.empty())throw std::runtime_error("Explicit /dev device paths require the Linux V4L2 backend.");
        if(!dshow_reserved_indices.insert(config_.camera_index).second)
            throw std::runtime_error("Camera index is already reserved by another workbench stream. Stop that stream before reopening.");
        reserved_=true;
        const auto identity=dshow_device_identity(config_.camera_index);
        require_camera_identity(config_.expected_device_identity,identity);
        if(!config_.expected_device_identity.empty())require_camera_mapping(enumerate_cameras(),config_.camera_index,config_.expected_device_identity);
        if (!camera_.open(config_.camera_index, cv::CAP_DSHOW))
            throw std::runtime_error("Cannot open webcam " + std::to_string(config_.camera_index) +
                ". Check index, Windows camera privacy permissions, connection, and other camera apps.");
        require_camera_identity(config_.expected_device_identity,dshow_device_identity(config_.camera_index));
        if(!config_.expected_device_identity.empty())require_camera_mapping(enumerate_cameras(),config_.camera_index,config_.expected_device_identity);
        controls_=make_dshow_controls(config_.camera_index,identity);
#elif defined(__linux__)
        const auto path=config_.device_path.empty() ? "/dev/video"+std::to_string(config_.camera_index) : config_.device_path;
        const auto identity=v4l2_device_identity(path);
        require_camera_identity(config_.expected_device_identity,identity);
        if(!camera_.open(path,cv::CAP_V4L2))throw std::runtime_error("Cannot open V4L2 capture "+path+". Check video-node capabilities, permissions and competing streams.");
        require_camera_identity(config_.expected_device_identity,v4l2_device_identity(path));
        controls_=make_v4l2_controls(path,identity);
#else
        throw std::runtime_error("Webcam capture is implemented for Windows DirectShow and Linux V4L2 only.");
#endif
    }
    cv::Mat read() override {
#ifdef _WIN32
        std::shared_lock<std::shared_mutex> lock(dshow_backend_mutex);
#endif
        cv::Mat image;
        if (!camera_.read(image) || image.empty())
            throw std::runtime_error("Webcam returned no frame. Check connection and restart capture.");
        if (image.type() != CV_8UC3)
            throw std::runtime_error("Unsupported webcam format: expected 8-bit BGR with 3 channels.");
        return image;
    }
    ControlList controls() override {return controls_ ? controls_->read() : unavailable_controls("Native controls unavailable on this platform.");}
    ControlReply set_control(ControlRequest request) override {return controls_ ? controls_->set(request) : ControlReply{false,{}, {},"Native controls unavailable."};}
    std::string control_backend() const override {
#ifdef __linux__
        return "V4L2 auxiliary control fd + OpenCV CAP_V4L2 capture; physical response unverified";
#else
        return "DirectShow auxiliary control filter + OpenCV DSHOW capture; stream effect unverified";
#endif
    }
    std::string control_identity() const override {return controls_ ? controls_->identity() : "Unknown";}
};
}
std::unique_ptr<CaptureSource> make_source(SourceConfig config) {
    if (config.kind == SourceKind::Synthetic) return std::make_unique<SyntheticSource>(config);
    return std::make_unique<WebcamSource>(std::move(config));
}
}
