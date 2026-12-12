#include "workbench/camera_workspace.hpp"
#include "workbench/capture_group.hpp"
#include <algorithm>
#include <utility>
namespace workbench {
void CameraWorkspace::clear() {
    source_.reset();session_id_=0;generation_=0;++context_;run_=0;noise_request_=0;
    settings={};frame_.reset();reference_.reset();controls_.reset();last_request_={};requested_=false;
    state_=CaptureState::Stopped;notice_.clear();
}
bool CameraWorkspace::bind(SourceConfig source,std::uint64_t session_id,std::uint64_t generation) {
    const bool changed=!source_ || session_id_!=session_id || !same_source(*source_,source);
    if(changed)clear();
    if(changed || generation_!=generation) {
        ++context_;frame_.reset();controls_.reset();last_request_={};requested_=false;
        noise_request_=0;settings.static_scene_confirmed=false;run_=0;
    }
    source_=std::move(source);session_id_=session_id;generation_=generation;return changed;
}
bool CameraWorkspace::owns(const std::shared_ptr<const Frame>& f) const {
    return source_ && session_id_ && f && f->session_id==session_id_ && same_source(f->source,*source_);
}
bool CameraWorkspace::observe(const CaptureStatus& s) {
    if(!source_ || !session_id_ || s.session_id!=session_id_ || (s.latest && !owns(s.latest)))return false;
    if(run_!=s.run_id) {
        run_=s.run_id;++context_;noise_request_=0;settings.static_scene_confirmed=false;
        last_request_={};requested_=false;notice_="Capture run changed: previous noise cleared; reconfirm fixed scene/settings.";
    }
    frame_=s.latest;controls_=s.controls;state_=s.state;
    if(frame_) {
        const auto size=frame_->bgr.size();
        if(size.width<=0 || size.height<=0)return false;
        settings.roi[0]=std::clamp(settings.roi[0],0,size.width-1);
        settings.roi[1]=std::clamp(settings.roi[1],0,size.height-1);
        settings.roi[2]=std::clamp(settings.roi[2],1,size.width-settings.roi[0]);
        settings.roi[3]=std::clamp(settings.roi[3],1,size.height-settings.roi[1]);
    }
    return true;
}
bool CameraWorkspace::keep_reference(std::shared_ptr<const Frame> f) {
    if(!owns(f))return false;
    reference_=std::move(f);return true;
}
bool CameraWorkspace::begin_noise() {
    if(!frame_ || state_!=CaptureState::Running || !settings.static_scene_confirmed ||
        (frame_->source.kind==SourceKind::Synthetic && frame_->source.scene==SyntheticScene::MovingBars) ||
        (controls_ && controls_->experiment.active))return false;
    ++noise_request_;notice_.clear();return true;
}
bool CameraWorkspace::submit_control(CaptureSession& session,ControlCommand command) const {
    const auto current=session.status();
    return source_ && session_id_ && session.session_id()==session_id_ && current.run_id==run_ && owns(current.latest) && session.submit_control(command);
}
void CameraWorkspace::submit() {
    if(!owns(frame_))return;
    AnalysisRequest r{frame_,reference_,{},noise_request_,settings.static_scene_confirmed,settings.software_white_balance,controls_};
    r.context_id=context_;
    if(settings.roi_enabled)r.roi=cv::Rect(settings.roi[0],settings.roi[1],settings.roi[2],settings.roi[3]);
    if(!requested_ || r.frame!=last_request_.frame || r.reference!=last_request_.reference || r.roi!=last_request_.roi ||
        r.noise_request!=last_request_.noise_request || r.static_scene_confirmed!=last_request_.static_scene_confirmed ||
        r.software_white_balance!=last_request_.software_white_balance || r.session_controls!=last_request_.session_controls) {
        analysis_.submit(r);last_request_=std::move(r);requested_=true;
    }
}
AnalysisStatus CameraWorkspace::status() const {
    auto s=analysis_.status();
    if(s.latest && (!owns(s.latest->request.frame) || s.latest->request.context_id!=context_ || s.latest->request.frame->run_id!=run_))s.latest.reset();
    return s;
}
}
