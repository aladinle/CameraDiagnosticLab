#pragma once
#include "workbench/analysis.hpp"
#include <array>
namespace workbench {
struct CameraAnalysisSettings {
    bool roi_enabled=false, static_scene_confirmed=false, software_white_balance=false;
    std::array<int,4> roi{0,0,640,480};
};
// Owner/UI-thread state; one bounded analysis worker per fixed capture slot (idle while unbound).
class CameraWorkspace {
public:
    CameraAnalysisSettings settings;
    bool bind(SourceConfig source,std::uint64_t session_id,std::uint64_t generation);
    void clear();
    bool observe(const CaptureStatus& status);
    void submit();
    AnalysisStatus status() const;
    bool keep_reference(std::shared_ptr<const Frame> frame);
    void clear_reference() {reference_.reset();}
    bool begin_noise();
    bool submit_control(CaptureSession& session,ControlCommand command) const;
    std::shared_ptr<const Frame> frame() const {return frame_;}
    std::shared_ptr<const Frame> reference() const {return reference_;}
    std::uint64_t context_id() const {return context_;}
    std::uint64_t generation() const {return generation_;}
    std::uint64_t noise_request() const {return noise_request_;}
    const std::string& notice() const {return notice_;}
private:
    bool owns(const std::shared_ptr<const Frame>& frame) const;
    AnalysisSession analysis_;
    std::optional<SourceConfig> source_;
    std::uint64_t session_id_=0,generation_=0,context_=0,run_=0,noise_request_=0;
    CaptureState state_=CaptureState::Stopped;
    std::shared_ptr<const Frame> frame_,reference_;
    std::shared_ptr<const ControlState> controls_;
    AnalysisRequest last_request_;
    bool requested_=false;
    std::string notice_;
};
}
