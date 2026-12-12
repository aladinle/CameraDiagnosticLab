#include "workbench/camera_workspace.hpp"
#include "workbench/capture_group.hpp"
#include <iostream>
#include <functional>
#include <stdexcept>
using namespace workbench;
using namespace std::chrono_literals;
void require(bool b,const char* m){if(!b)throw std::runtime_error(m);}
void until(const std::function<bool()>& ready){const auto end=Clock::now()+7s;while(Clock::now()<end){if(ready())return;std::this_thread::sleep_for(2ms);}throw std::runtime_error("Workspace deadline exceeded");}
int main(){try {
    cv::setNumThreads(1);CaptureGroup group;SourceConfig a,b;a.scene=b.scene=SyntheticScene::StaticNoise;a.seed=10;b.seed=20;b.noise_sigma=4;
    require(group.configure({a,b}) && group.start_all()==2,"Two synthetic sources");
    CameraWorkspace first,second;
    first.bind(a,group.session(0).session_id(),group.generation());second.bind(b,group.session(1).session_id(),group.generation());
    auto tick=[&]{for(std::size_t i=0;i<2;++i){auto& w=i?second:first;w.observe(group.session(i).status());w.submit();}};
    until([&]{tick();return first.status().latest && second.status().latest;});
    require(first.frame()->run_id==second.frame()->run_id && first.frame()->session_id!=second.frame()->session_id,"Local run IDs may collide; session IDs must not");
    const auto submissions=group.session(0).status().stats.display_submitted;
    group.session(0).record_display_submission(second.frame());
    require(group.session(0).status().stats.display_submitted==submissions,"Peer frame cannot count as this camera's display");
    require(!first.observe(group.session(1).status()),"Wrong session status rejected");
    require(!first.keep_reference(second.frame()),"Cross-camera reference rejected");
    auto peer_with_same_config=std::make_shared<Frame>(*second.frame());peer_with_same_config->source=a;
    require(!first.keep_reference(peer_with_same_config),"Identical source configuration still cannot bypass session ownership");
    auto mismatched_status=group.session(1).status();mismatched_status.session_id=group.session(0).session_id();mismatched_status.latest=peer_with_same_config;
    require(!first.observe(mismatched_status),"Frame owner must also match, not just status owner");
    require(first.keep_reference(first.frame()) && second.keep_reference(second.frame()),"Own immutable references retained");
    const auto ref0=first.reference(),ref1=second.reference();const auto pixels0=ref0->bgr.clone(),pixels1=ref1->bgr.clone();
    first.settings.roi_enabled=true;first.settings.roi={8,8,64,48};first.settings.software_white_balance=true;
    second.settings.roi_enabled=true;second.settings.roi={20,12,80,60};
    ControlCommand command;command.request={ControlId::Exposure,-5,false};
    require(!first.submit_control(group.session(1),command),"Wrong-session control routing rejected");
    require(first.submit_control(group.session(0),command),"Own control dispatched");command.request.value=-4.5;
    require(second.submit_control(group.session(1),command),"Second control dispatched separately");
    until([&]{tick();const auto c0=group.session(0).status().controls,c1=group.session(1).status().controls;
        return c0 && c1 && c0->values[0].reported==-5 && c1->values[0].reported==-4.5;});
    require(group.session(0).status().controls->history.size()==1 && group.session(1).status().controls->history.size()==1,
        "Rejected cross-camera request must not enter peer history");
    const auto control_frame0=group.session(0).status().stats.captured,control_frame1=group.session(1).status().stats.captured;
    until([&]{tick();return group.session(0).status().stats.captured>control_frame0+3 && group.session(1).status().stats.captured>control_frame1+3;});
    first.settings.static_scene_confirmed=second.settings.static_scene_confirmed=true;
    require(first.begin_noise() && second.begin_noise(),"Independent noise requests");
    until([&]{tick();const auto x=first.status().latest,y=second.status().latest;return x && y && x->noise.complete && y->noise.complete;});
    auto r0=first.status().latest,r1=second.status().latest;
    require(r0->metrics->roi==cv::Rect(8,8,64,48) && r1->metrics->roi==cv::Rect(20,12,80,60),"Independent ROI");
    require(r0->white_balance && !r1->white_balance && r0->reference_metrics && r1->reference_metrics,"Independent WB/references");
    require(r0->request.frame->session_id==group.session(0).session_id() && r1->request.frame->session_id==group.session(1).session_id(),"Result owner identity");
    require(first.reference()==ref0 && second.reference()==ref1 && cv::norm(ref0->bgr,pixels0,cv::NORM_INF)==0 && cv::norm(ref1->bgr,pixels1,cv::NORM_INF)==0,"References never mutated by peer/control/WB");
    group.session(0).request_stop();until([&]{tick();return !capture_active(group.session(0).status().state);});
    require(!first.begin_noise(),"Stopped camera cannot start noise");
    const auto second_run=group.session(1).status().run_id;
    require(group.start(0),"Restart only first");
    until([&]{tick();const auto x=first.status().latest;return x && x->request.frame->run_id==2;});
    require(!first.settings.static_scene_confirmed && !first.status().latest->noise.complete && first.noise_request()==0,"Restart clears stale noise/confirmation");
    require(first.reference()==ref0 && first.settings.roi[0]==8 && first.settings.software_white_balance,"Restart preserves ROI/WB/reference for same source");
    require(second.status().latest->noise.complete && group.session(1).status().run_id==second_run && second.reference()==ref1,"Restart does not reset peer analysis");
    group.stop_all();
    const auto generation=group.generation();require(!first.bind(a,group.session(0).session_id(),generation),"Same binding preserves drafts");
    require(group.configure({b,a}),"Reassign source slots while stopped");
    require(first.bind(b,group.session(0).session_id(),group.generation()) && !first.reference() && !first.settings.roi_enabled && !first.status().latest,"Reassigned source clears old workspace");
    require(!first.submit_control(group.session(0),command),"No stale-run control after rebind");
    // Pure, explicitly synthetic geometry fixture verifies clamping without changing drivers.
    CaptureStatus resized;resized.session_id=group.session(0).session_id();resized.run_id=3;resized.state=CaptureState::Running;
    auto small=std::make_shared<Frame>();small->source=b;small->session_id=resized.session_id;small->run_id=3;small->bgr=cv::Mat(10,12,CV_8UC3,cv::Scalar(50,50,50));resized.latest=small;
    first.settings.roi={100,100,999,999};require(first.observe(resized) && first.settings.roi==std::array<int,4>{11,9,1,1},"Geometry clamp remains in own frame");
    first.clear();require(!first.frame() && !first.reference() && !first.status().latest,"Deselection clears retained state and filters late results");
    std::cout<<"PASS: isolated per-camera ROI/reference/WB/noise, owned controls/session IDs, restart and reassignment\n";return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
