#include "workbench/capture_group.hpp"
#include <utility>
namespace workbench {
bool capture_active(CaptureState s) {return s==CaptureState::Starting || s==CaptureState::Running || s==CaptureState::Stopping;}
bool same_source(const SourceConfig& a,const SourceConfig& b) {
    return a.kind==b.kind && a.camera_index==b.camera_index && a.device_path==b.device_path && a.scene==b.scene &&
        a.noise_sigma==b.noise_sigma && a.seed==b.seed && a.expected_device_identity==b.expected_device_identity;
}
CaptureGroup::~CaptureGroup() {request_stop_all();} // Member destructors join only after every stop request.
bool CaptureGroup::any_active() const {
    for(const auto& s:sessions_)if(capture_active(s.status().state))return true;
    return false;
}
bool CaptureGroup::configure(std::vector<SourceConfig> sources) {
    if(any_active()) {error_="Stop all streams before changing sources.";return false;}
    if(sources.size()>capacity) {error_="At most two capture sources are supported.";return false;}
    for(std::size_t i=0;i<sources.size();++i) {
        const auto& a=sources[i];
        if(a.kind!=SourceKind::Webcam)continue;
        if(a.camera_index<0 || (sources.size()>1 && a.expected_device_identity.empty())) {
            error_="Concurrent webcams require identified camera selections and valid indices.";return false;
        }
        for(std::size_t j=0;j<i;++j) {
            const auto& b=sources[j];if(b.kind!=SourceKind::Webcam)continue;
            const bool same_endpoint=(!a.device_path.empty() && a.device_path==b.device_path) ||
                (a.device_path.empty() && b.device_path.empty() && a.camera_index==b.camera_index);
            if(same_endpoint || (!a.expected_device_identity.empty() && a.expected_device_identity==b.expected_device_identity)) {
                error_="The same camera cannot occupy two capture slots.";return false;
            }
        }
    }
    bool changed=sources.size()!=sources_.size();
    if(!changed)for(std::size_t i=0;i<sources.size();++i)changed=changed || !same_source(sources[i],sources_[i]);
    if(changed) {
        for(auto& s:sessions_)s.clear_retained();
        sources_=std::move(sources);++generation_;
    }
    error_.clear();return true;
}
bool CaptureGroup::start(std::size_t slot,std::unique_ptr<CaptureSource> source,CaptureSession::Processor processor) {
    if(slot>=sources_.size()) {error_="Choose a source for this slot first.";return false;}
    return sessions_[slot].start(sources_[slot],std::move(source),std::move(processor));
}
std::size_t CaptureGroup::start_all() {
    std::size_t started=0;
    for(std::size_t i=0;i<sources_.size();++i)
        if(!capture_active(sessions_[i].status().state) && start(i))++started;
    return started;
}
void CaptureGroup::request_stop_all() {for(auto& s:sessions_)s.request_stop();}
void CaptureGroup::stop_all() {request_stop_all();for(auto& s:sessions_)s.stop();}
}
