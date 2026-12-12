#include "workbench/controls_ui.hpp"
#include <imgui.h>
#include <algorithm>
#include <array>
#include <cfloat>
namespace workbench {
void ControlPanel::draw(CaptureSession& capture,const CaptureStatus& status,bool& scene_confirmed,bool closing,const std::function<bool(ControlCommand)>& dispatch) {
    if(!ImGui::CollapsingHeader("Camera controls and basic 3A"))return;
    if(!status.controls || !status.controls->initialized){ImGui::TextWrapped("Start capture to discover controls. Synthetic controls are simulations.");return;}
    const auto& s=*status.controls;
    if(run_!=status.run_id){run_=status.run_id;for(std::size_t i=0;i<control_count;++i){requested_[i]=s.values[i].reported.value_or(s.values[i].minimum);automatic_[i]=s.values[i].reported_auto.value_or(false);}}
    const bool running=status.state==CaptureState::Running && !closing;
    auto send=[&](ControlCommand command){message_=(dispatch?dispatch(command):capture.submit_control(command))?"Request queued on capture worker.":"Request not queued: wrong camera, capture not Running, invalid input, or eight-command queue full.";};
    ImGui::TextWrapped("%s",s.backend.c_str());
    if(ImGui::TreeNode("Device identity / control evidence")){ImGui::TextWrapped("%s",s.device_identity.c_str());ImGui::TreePop();}
    ImGui::TextColored(ImVec4(1,.7f,.2f,1),"Physical behavior: NOT VERIFIED");
    for(std::size_t i=0;i<control_count;++i) {
        const auto& c=s.values[i];ImGui::PushID(static_cast<int>(i));ImGui::Separator();
        ImGui::Text("%s%s",control_name(c.id),c.simulated?" / SIMULATED":"");
        ImGui::TextWrapped("%s",c.units.empty()?"Units unavailable":c.units.c_str());
        if(c.supported)ImGui::Text("Range %.3f..%.3f | step %.3f",c.minimum,c.maximum,c.step);
        ImGui::BeginDisabled(!running || !c.supported || !c.manual_supported || automatic_[i]);
        ImGui::SetNextItemWidth(ImGui::GetFontSize()*10);ImGui::InputDouble("Request",&requested_[i],0,0,"%.3f");ImGui::EndDisabled();
        ImGui::BeginDisabled(!running || !c.supported || !c.auto_supported);
        ImGui::Checkbox("Backend auto mode",&automatic_[i]);ImGui::EndDisabled();
        ImGui::BeginDisabled(!running || !c.supported || (automatic_[i] ? !c.auto_supported : !c.manual_supported));
        if(ImGui::Button("Apply"))send({ControlCommandKind::Set,{c.id,requested_[i],automatic_[i]},128,false});
        ImGui::EndDisabled();ImGui::SameLine();
        if(c.reported)ImGui::Text("Backend: %.3f",*c.reported);else ImGui::TextDisabled("Backend: unknown");
        if(c.requested)ImGui::Text("Last dispatched %.3f | setter %s",*c.requested,c.last_set_accepted.value_or(false)?"accepted":"rejected");
        if(c.reported_auto)ImGui::Text("Reported mode: %s",*c.reported_auto?"auto":"manual");else ImGui::TextDisabled("Reported mode: unknown");
        ImGui::TextWrapped("%s",c.reason.c_str());ImGui::PopID();
    }
    ImGui::Separator();ImGui::Checkbox("Fixed scene / settings (user assertion)",&scene_confirmed);
    ImGui::SetNextItemWidth(-1);ImGui::SliderFloat("##AE target",&target_,16,235,"AE target %.0f DN");
    const auto& exposure=s.values[control_index(ControlId::Exposure)];const auto& focus=s.values[control_index(ControlId::Focus)];
    const bool can_ae=exposure.supported && exposure.manual_supported && exposure.reported && exposure.reported_auto && exposure.log2_exposure && exposure.minimum<exposure.maximum;
    const bool can_focus=focus.supported && focus.manual_supported && focus.reported && focus.reported_auto && focus.step>0 && (focus.maximum-focus.minimum)/focus.step>=2;
    ImGui::BeginDisabled(!running || !scene_confirmed || !can_ae || s.experiment.active);
    if(ImGui::Button("Start AE feedback experiment"))send({ControlCommandKind::StartAutoExposure,{},target_,true});ImGui::EndDisabled();
    ImGui::BeginDisabled(!running || !scene_confirmed || !can_focus || s.experiment.active);
    if(ImGui::Button("Start focus scoring sweep"))send({ControlCommandKind::StartFocusSweep,{},128,true});ImGui::EndDisabled();
    ImGui::BeginDisabled(!running || !s.experiment.active);
    if(ImGui::Button("Cancel experiment"))send({ControlCommandKind::Cancel,{}});ImGui::EndDisabled();
    ImGui::TextWrapped("AE retains its last manual exposure/mode; it does not apply post-capture brightness. Focus sweep scores up to nine positions then requests the initial position/mode back. Driver response and lens motion remain unverified.");
    const auto& e=s.experiment;
    ImGui::Text("Experiment %s | %d updates | %.0f ms",e.active?"active":"idle/finished",e.iterations,e.elapsed_ms);
    if(!e.message.empty())ImGui::TextWrapped("%s",e.message.c_str());
    if(e.last_feedback) {
        if(e.kind==ExperimentKind::AutoExposure)ImGui::Text("Last mean %.2f DN | target error %+.2f",e.last_feedback->brightness,e.last_feedback->brightness-e.target);
        else ImGui::Text("Last mean %.2f DN | sharpness %.2f",e.last_feedback->brightness,e.last_feedback->sharpness);
    }
    if(!e.focus_samples.empty()) {
        std::array<float,9> scores{};for(std::size_t i=0;i<e.focus_samples.size();++i)scores[i]=static_cast<float>(e.focus_samples[i].score);
        ImGui::PlotLines("##focus scores",scores.data(),static_cast<int>(e.focus_samples.size()),0,"Sharpness by sweep order",0,FLT_MAX,ImVec2(-1,ImGui::GetFontSize()*4));
    }
    if(e.best_focus)ImGui::Text("Best observed position %.3f | score %.2f",*e.best_focus,*e.best_score);
    if(e.restore_accepted)ImGui::Text("Restore setter %s | readback %s",*e.restore_accepted?"accepted":"rejected",e.restore_readback_matches==true?"matches":"not confirmed");
    if(e.best_focus){ImGui::BeginDisabled(!running || !focus.supported || s.experiment.active);if(ImGui::Button("Request best scored position"))send({ControlCommandKind::Set,{ControlId::Focus,*e.best_focus,false}});ImGui::EndDisabled();}
    std::array<float,121> means{},exposures{};int mean_count=0,exposure_count=0;
    for(const auto& h:s.history){if(h.feedback)means[mean_count++]=static_cast<float>(h.feedback->brightness);if(h.request.id==ControlId::Exposure)exposures[exposure_count++]=static_cast<float>(h.request.value);}
    if(e.last_feedback && mean_count<121)means[mean_count++]=static_cast<float>(e.last_feedback->brightness);
    if(mean_count)ImGui::PlotLines("##AE history",means.data(),mean_count,0,"Observed mean DN (bounded history)",0,255,ImVec2(-1,ImGui::GetFontSize()*4));
    if(exposure_count)ImGui::PlotLines("##exposure history",exposures.data(),exposure_count,0,"Requested exposure history",FLT_MAX,FLT_MAX,ImVec2(-1,ImGui::GetFontSize()*4));
    if(ImGui::TreeNode("Parameter history / focus samples")) {
        ImGui::Text("Retained %zu/120; evicted %llu",s.history.size(),static_cast<unsigned long long>(s.dropped_history));
        const auto first=s.history.size()>12?s.history.size()-12:0;
        for(std::size_t i=first;i<s.history.size();++i){const auto& h=s.history[i];ImGui::TextWrapped("%.0fms %s request %.3f -> %s; readback %s",h.elapsed_ms,control_name(h.request.id),h.request.value,h.reply.accepted?"accepted":"rejected",h.reply.reported?std::to_string(*h.reply.reported).c_str():"unknown");}
        for(const auto& f:e.focus_samples)ImGui::Text("Focus %.3f -> score %.2f / frame %llu",f.reported,f.score,static_cast<unsigned long long>(f.frame_id));
        ImGui::TreePop();
    }
    if(!message_.empty())ImGui::TextWrapped("%s",message_.c_str());if(!s.error.empty())ImGui::TextWrapped("Control error: %s",s.error.c_str());
}
}
