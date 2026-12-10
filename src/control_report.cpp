#include "workbench/control_report.hpp"
#include "workbench/json.hpp"
namespace workbench {
namespace {
void optional_number(std::ostream& out,std::optional<double> value){if(value)json_number(out,*value);else out<<"null";}
void optional_bool(std::ostream& out,std::optional<bool> value){if(value)out<<(*value?"true":"false");else out<<"null";}
void reply_json(std::ostream& out,const ControlReply& reply) {
    out<<"{\"setter_accepted\":"<<(reply.accepted?"true":"false")<<",\"reported\":";optional_number(out,reply.reported);
    out<<",\"reported_auto\":";optional_bool(out,reply.reported_auto);out<<",\"message\":";json_string(out,reply.message);out<<'}';
}
}
void write_controls_json(std::ostream& out,const std::shared_ptr<const ControlState>& state) {
    if(!state){out<<"null";return;}const auto& s=*state;
    out<<"{\"backend\":";json_string(out,s.backend);out<<",\"device_identity\":";json_string(out,s.device_identity);
    out<<",\"initialized\":"<<(s.initialized?"true":"false")<<",\"physical_behavior_verified\":"<<(s.physical_behavior_verified?"true":"false")
       <<",\"revision\":"<<s.revision<<",\"error\":";json_string(out,s.error);out<<",\"controls\":[";
    for(std::size_t i=0;i<s.values.size();++i) {
        if(i)out<<',';
        const auto& c=s.values[i];
        out<<"{\"name\":";json_string(out,control_name(c.id));out<<",\"supported\":"<<(c.supported?"true":"false")
           <<",\"manual_supported\":"<<(c.manual_supported?"true":"false")<<",\"auto_supported\":"<<(c.auto_supported?"true":"false")
           <<",\"simulated\":"<<(c.simulated?"true":"false")<<",\"units\":";json_string(out,c.units);
        out<<",\"reason\":";json_string(out,c.reason);out<<",\"range\":";
        if(c.supported) {out<<"{\"min\":";json_number(out,c.minimum);out<<",\"max\":";json_number(out,c.maximum);out<<",\"step\":";json_number(out,c.step);out<<",\"default\":";json_number(out,c.default_value);out<<'}';}else out<<"null";
        out<<",\"requested\":";optional_number(out,c.requested);out<<",\"requested_auto\":";optional_bool(out,c.requested_auto);
        out<<",\"setter_accepted\":";optional_bool(out,c.last_set_accepted);out<<",\"backend_reported\":";optional_number(out,c.reported);
        out<<",\"reported_auto\":";optional_bool(out,c.reported_auto);out<<'}';
    }
    const auto& e=s.experiment;
    out<<"],\"experiment\":{\"kind\":\""<<(e.kind==ExperimentKind::AutoExposure?"auto_exposure":e.kind==ExperimentKind::FocusSweep?"focus_sweep":"none")
       <<"\",\"active\":"<<(e.active?"true":"false")<<",\"simulated\":"<<(e.simulated?"true":"false")
       <<",\"static_scene_confirmed_by_user\":"<<(e.static_scene_confirmed?"true":"false")<<",\"converged\":"<<(e.converged?"true":"false")
       <<",\"iterations\":"<<e.iterations<<",\"elapsed_ms\":";json_number(out,e.elapsed_ms);out<<",\"target_dn\":";if(e.kind==ExperimentKind::AutoExposure)json_number(out,e.target);else out<<"null";
    out<<",\"message\":";json_string(out,e.message);out<<",\"best_focus\":";optional_number(out,e.best_focus);out<<",\"best_score\":";optional_number(out,e.best_score);
    out<<",\"restore_setter_accepted\":";optional_bool(out,e.restore_accepted);
    out<<",\"restore_readback_matches\":";optional_bool(out,e.restore_readback_matches);
    out<<",\"last_feedback_frame_id\":";if(e.feedback_frame_id)out<<*e.feedback_frame_id;else out<<"null";
    out<<",\"last_feedback\":";
    if(e.last_feedback) {out<<"{\"brightness_dn\":";json_number(out,e.last_feedback->brightness);out<<",\"sharpness_dn2\":";json_number(out,e.last_feedback->sharpness);out<<",\"brightness_error_dn\":";if(e.kind==ExperimentKind::AutoExposure)json_number(out,e.last_feedback->brightness-e.target);else out<<"null";out<<'}';}else out<<"null";out<<",\"focus_samples\":[";
    for(std::size_t i=0;i<e.focus_samples.size();++i){if(i)out<<',';const auto& f=e.focus_samples[i];out<<"{\"requested\":";json_number(out,f.requested);out<<",\"reported\":";json_number(out,f.reported);out<<",\"score\":";json_number(out,f.score);out<<",\"elapsed_ms\":";json_number(out,f.elapsed_ms);out<<",\"frame_id\":"<<f.frame_id<<'}';}
    out<<"]},\"dropped_history\":"<<s.dropped_history<<",\"history\":[";
    for(std::size_t i=0;i<s.history.size();++i) {
        if(i)out<<',';
        const auto& h=s.history[i];out<<"{\"elapsed_ms\":";json_number(out,h.elapsed_ms);out<<",\"next_capture_frame_id\":"<<h.frame_id<<",\"control\":";
        json_string(out,control_name(h.request.id));out<<",\"requested\":";json_number(out,h.request.value);out<<",\"requested_auto\":"<<(h.request.automatic?"true":"false")<<",\"reply\":";reply_json(out,h.reply);
        out<<",\"feedback\":";if(h.feedback){out<<"{\"brightness_dn\":";json_number(out,h.feedback->brightness);out<<",\"sharpness_dn2\":";json_number(out,h.feedback->sharpness);out<<'}';}else out<<"null";out<<'}';
    }
    out<<"],\"limitations\":\"Requested, setter accepted, and backend-reported values are separate evidence. Physical behavior is not inferred. Synthetic actuators are simulations. DirectShow auxiliary-filter readback may not prove active capture-stream response. AE is decoded-brightness feedback using manual log2 exposure; focus scores are scene/noise dependent.\"}";
}
}
