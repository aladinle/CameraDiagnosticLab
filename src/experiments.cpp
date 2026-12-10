#include "workbench/experiments.hpp"
#include <algorithm>
#include <cmath>
namespace workbench {
void Experiment::elapsed(Time now) {status_.elapsed_ms=std::chrono::duration<double,std::milli>(now-started_).count();}
std::optional<ControlRequest> Experiment::start(const ControlCommand& command,const ControlList& controls,Time now) {
    status_={}; started_=now; restore_.reset(); positions_.clear(); position_=0; restoring_=false;
    last_frame_.reset(); settling_=2; samples_=0; score_sum_=0;
    const auto id=command.kind==ControlCommandKind::StartFocusSweep ? ControlId::Focus : ControlId::Exposure;
    const auto& c=controls[control_index(id)];
    status_.kind=id==ControlId::Focus ? ExperimentKind::FocusSweep : ExperimentKind::AutoExposure;
    status_.simulated=c.simulated; status_.target=command.target;status_.static_scene_confirmed=command.static_scene_confirmed;
    if(!command.static_scene_confirmed) {status_.message="Confirm a fixed scene and stable settings first.";return {};}
    if(!c.reported || !c.reported_auto || !valid_control_request(c,{id,*c.reported,false}) || c.minimum==c.maximum) {
        status_.message="Experiment requires discovered manual range, valid readback and mode.";return {};
    }
    if(id==ControlId::Exposure && !c.log2_exposure) {status_.message="AE requires documented log2 exposure units.";return {};}
    if(id==ControlId::Exposure && (!std::isfinite(command.target) || command.target<16 || command.target>235)) {
        status_.message="AE target must be finite and in 16..235 DN.";return {};
    }
    status_.active=true;
    if(id==ControlId::Focus) {
        if(*c.reported_auto && !c.auto_supported) {status_.active=false;status_.message="Cannot restore the reported initial focus mode; sweep disabled.";return {};}
        restore_=ControlRequest{id,*c.reported,*c.reported_auto};
        for(int i=0;i<9;++i) {
            const double value=quantize_control(c,c.minimum+(c.maximum-c.minimum)*i/8.0);
            if(positions_.empty() || value!=positions_.back()) positions_.push_back(value);
        }
        if(positions_.size()<3) {restore_.reset();status_.active=false;status_.message="Focus sweep needs at least three distinct supported positions.";return {};}
        status_.message="Focus sweep: wait two observed frames, average three scores per position.";
        return ControlRequest{id,positions_.front(),false};
    }
    status_.message="AE feedback experiment: manual log2 exposure; fixed target and bounded updates.";
    return ControlRequest{id,*c.reported,false}; // Explicitly disable backend auto mode.
}
std::optional<ControlRequest> Experiment::finish(const std::string& reason,Time now) {
    elapsed(now);status_.message=reason;status_.active=false;
    if(restore_) {restoring_=true;status_.restore_accepted.reset();return restore_;}
    return {};
}
std::optional<ControlRequest> Experiment::cancel(const std::string& reason,Time now) {return finish(reason,now);}
std::optional<ControlRequest> Experiment::timeout(Time now) {
    if(!status_.active) return {};
    elapsed(now);
    if(status_.elapsed_ms>(status_.kind==ExperimentKind::FocusSweep ? 20000 : 10000))
        return finish("Experiment timeout; camera/scene convergence not established.",now);
    return {};
}
void Experiment::applied(const ControlRequest&,const ControlReply& reply,Time now) {
    elapsed(now);
    if(restoring_) {
        status_.restore_accepted=reply.accepted;
        if(reply.reported && reply.reported_auto && restore_)
            status_.restore_readback_matches=std::abs(*reply.reported-restore_->value)<1e-6 && *reply.reported_auto==restore_->automatic;
        if(reply.accepted && status_.restore_readback_matches!=true) status_.message+=" Restore readback/mode not confirmed.";
        status_.message+=reply.accepted ? " Initial focus/mode restore accepted by backend; physical behavior unverified." : " WARNING: initial focus/mode restore rejected; inspect control state.";
        restoring_=false;restore_.reset();return;
    }
    if(!reply.accepted) {status_.active=false;status_.message="Control request rejected: "+reply.message;return;}
    settling_=2;samples_=0;score_sum_=0;
}
std::optional<ControlRequest> Experiment::observe(const ControlFeedback& f,std::uint64_t frame_id,const ControlList& controls,Time now) {
    if(!status_.active || (last_frame_ && frame_id<=*last_frame_)) return {};
    last_frame_=frame_id;elapsed(now);
    if(!std::isfinite(f.brightness) || !std::isfinite(f.sharpness)) return finish("Invalid feedback; experiment stopped.",now);
    if(auto timed=timeout(now)) return timed;
    if(!status_.active) return {};
    if(settling_>0) {--settling_;return {};}
    status_.last_feedback=f;status_.feedback_frame_id=frame_id;
    if(status_.kind==ExperimentKind::AutoExposure) {
        const auto& c=controls[control_index(ControlId::Exposure)];
        if(!c.reported || !c.reported_auto || *c.reported_auto) return finish("AE requires manual exposure readback.",now);
        if(std::abs(f.brightness-status_.target)<=5) {status_.converged=true;return finish("AE brightness target reached; last manual exposure retained. Physical behavior unverified.",now);}
        if(status_.iterations>=24) return finish("AE iteration limit; target not reached.",now);
        const double correction=std::clamp(std::log2(status_.target/std::max(f.brightness,1.0)),-1.0,1.0);
        const double next=quantize_control(c,*c.reported+correction);
        if(next==*c.reported) return finish("AE range/step limited; target not reached.",now);
        ++status_.iterations;
        return ControlRequest{ControlId::Exposure,next,false};
    }
    const auto& c=controls[control_index(ControlId::Focus)];
    if(!c.reported || !c.reported_auto || *c.reported_auto || std::abs(*c.reported-positions_[position_])>c.step*.51)
        return finish("Focus readback/mode differs from requested position; stopped.",now);
    score_sum_+=f.sharpness;
    if(++samples_<3) return {};
    const double score=score_sum_/3;
    status_.focus_samples.push_back({positions_[position_],*c.reported,score,status_.elapsed_ms,frame_id});
    if(!status_.best_score || score>*status_.best_score) {status_.best_score=score;status_.best_focus=*c.reported;}
    ++status_.iterations;
    if(++position_==positions_.size()) return finish("Focus scoring sweep complete; best observed score is scene/noise dependent, not physical autofocus verification.",now);
    return ControlRequest{ControlId::Focus,positions_[position_],false};
}
}
