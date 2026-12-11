#include "workbench/capture.hpp"
#include "workbench/experiments.hpp"
#include "workbench/metrics.hpp"
#include "workbench/white_balance.hpp"
#include <atomic>
#include <cmath>
#include <functional>
#include <iostream>
#include <limits>
#include <stdexcept>
#ifdef _WIN32
#include "workbench/com_apartment.hpp"
#endif
using namespace workbench;
using namespace std::chrono_literals;
namespace {
void require(bool value,const char* message){if(!value)throw std::runtime_error(message);}
void com_apartments() {
#ifdef _WIN32
    for(int model:{-1,static_cast<int>(COINIT_MULTITHREADED),static_cast<int>(COINIT_APARTMENTTHREADED)}) {
        std::exception_ptr error;
        std::thread thread([&] {
            try {
                const bool initialized=model>=0;
                if(initialized) require(SUCCEEDED(CoInitializeEx(nullptr,static_cast<DWORD>(model))),"Test COM initialization");
                {
                    ComApartment apartment;require(SUCCEEDED(apartment.result),"Controls accept cold/MTA/pre-existing OpenCV-like STA worker");
                    APTTYPE type;APTTYPEQUALIFIER qualifier;
                    require(SUCCEEDED(CoGetApartmentType(&type,&qualifier)),"COM model available");
                    const bool sta=model==static_cast<int>(COINIT_APARTMENTTHREADED);
                    require(sta ? type==APTTYPE_STA || type==APTTYPE_MAINSTA : type==APTTYPE_MTA,"Existing model preserved");
                }
                APTTYPE type;APTTYPEQUALIFIER qualifier;
                if(initialized) {
                    require(SUCCEEDED(CoGetApartmentType(&type,&qualifier)),"Guard must not uninitialize caller's COM reference");
                    CoUninitialize();
                }
                require(CoGetApartmentType(&type,&qualifier)==CO_E_NOTINITIALIZED,"All successful COM references balanced");
            } catch(...) {error=std::current_exception();}
        });
        thread.join();if(error)std::rethrow_exception(error);
    }
#endif
}
void expect_near(double actual,double expected,double tolerance,const char* message){require(std::isfinite(actual)&&std::abs(actual-expected)<=tolerance,message);}
CaptureStatus until(CaptureSession& session,const std::function<bool(const CaptureStatus&)>& done) {
    const auto deadline=Clock::now()+8s;
    while(Clock::now()<deadline) {auto s=session.status();if(done(s))return s;std::this_thread::sleep_for(2ms);}
    throw std::runtime_error("Controls test timeout");
}
ControlList simulation() {auto source=make_source({});source->open();return source->controls();}
void validation_and_white_balance() {
    auto values=simulation();const auto& exposure=values[0];
    auto integer_exposure=exposure;integer_exposure.minimum=-13;integer_exposure.maximum=-1;integer_exposure.step=1;
    require(valid_control_request(integer_exposure,{ControlId::Exposure,-5.99999999,false}) &&
        static_cast<long>(quantize_control(integer_exposure,-5.99999999))==-6,"DirectShow near-grid request quantizes rather than truncates");
    require(exposure.supported && exposure.manual_supported && exposure.simulated && exposure.log2_exposure,"Simulated exposure discovery");
    require(valid_control_request(exposure,{ControlId::Exposure,-6.25,false}),"Valid stepped control");
    for(double value:{-9.,1.,-6.1,std::numeric_limits<double>::quiet_NaN(),std::numeric_limits<double>::infinity()})
        require(!valid_control_request(exposure,{ControlId::Exposure,value,false}),"Reject range/step/nonfinite request");
    require(!valid_control_request(exposure,{ControlId::Exposure,-4,true}),"Unsupported backend auto disabled");
    expect_near(quantize_control(exposure,-6.1),-6,1e-12,"Grid quantization");
    cv::Mat cast(5,7,CV_8UC3,cv::Scalar(50,100,150));auto before=cast.clone();
    const auto balanced=gray_world_white_balance(cast,{0,0,7,5});
    require(balanced.bgr.at<cv::Vec3b>(0,0)==cv::Vec3b(100,100,100),"Gray-world known neutralization");
    expect_near(balanced.gains_bgr[0],2,1e-12,"Blue channel gain");expect_near(balanced.gains_bgr[2],2./3,1e-12,"Red channel gain");
    require(cv::norm(cast,before,cv::NORM_INF)==0,"Software WB preserves input");
    auto black=gray_world_white_balance(cv::Mat::zeros(2,2,CV_8UC3),{0,0,2,2});
    require(cv::countNonZero(black.bgr.reshape(1))==0,"Black has no manufactured signal");
    bool failed=false;try{gray_world_white_balance(cast,{-1,0,1,1});}catch(const std::invalid_argument&){failed=true;}
    require(failed,"WB invalid ROI rejected");
}
void decisions() {
    auto values=simulation();Experiment e;auto now=Clock::now();
    ControlCommand ae;ae.kind=ControlCommandKind::StartAutoExposure;ae.static_scene_confirmed=true;ae.target=128;
    values[0].reported=-7;
    auto action=e.start(ae,values,now);require(action.has_value(),"AE start decision");
    e.applied(*action,{true,-7,false,"simulated"},now);
    auto apply=[&](const ControlRequest& r){values[control_index(r.id)].reported=r.value;values[control_index(r.id)].reported_auto=r.automatic;e.applied(r,{true,r.value,r.automatic,"simulated"},now);};
    for(std::uint64_t i=0;i<30 && e.status().active;++i) {
        now+=33ms;
        const double brightness=128*std::exp2(*values[0].reported+4);
        if(auto next=e.observe({brightness,100},i,values,now))apply(*next);
    }
    require(e.status().converged && !e.status().active && e.status().iterations==3,"AE reaches known model target in three bounded updates");
    values[0].reported=-4;ae.static_scene_confirmed=false;
    require(!e.start(ae,values,now) && !e.status().active,"Scene acknowledgment required");
    ae.static_scene_confirmed=true;values[0].log2_exposure=false;
    require(!e.start(ae,values,now),"Unknown exposure units disable AE");values[0].log2_exposure=true;
    auto unsupported=unavailable_controls("No hardware support");require(!e.start(ae,unsupported,now),"Unsupported AE disabled");
    ControlCommand sweep;sweep.kind=ControlCommandKind::StartFocusSweep;sweep.static_scene_confirmed=true;
    auto first=e.start(sweep,values,now);require(first.has_value(),"Focus start decision");apply(*first);
    for(std::uint64_t i=100;i<200 && e.status().active;++i) {
        now+=33ms;const double position=*values[3].reported;
        if(auto next=e.observe({128,100-std::pow(position-5,2)},i,values,now))apply(*next);
    }
    require(!e.status().active && e.status().focus_samples.size()==9 && e.status().best_focus==5,"Known focus optimum scored across nine positions");
    require(e.status().restore_accepted==true && values[3].reported==5,"Initial focus restored after sweep");
    first=e.start(sweep,values,now);apply(*first);
    auto restore=e.cancel("test cancel",now);require(restore && restore->value==5,"Cancel produces initial focus restore");apply(*restore);
    require(e.status().restore_accepted==true,"Cancel restore accepted");
    first=e.start(sweep,values,now);apply(*first);
    restore=e.timeout(now+21s);require(restore && !e.status().active,"Focus timeout bounded and restores");
    e.applied(*restore,{false,{}, {},"injected restore rejection"},now+21s);
    require(e.status().restore_accepted==false,"Restore failure explicitly retained");
    first=e.start(ae,values,now);e.applied(*first,{false,{}, {},"injected setter rejection"},now);
    require(!e.status().active && e.status().message.find("rejected")!=std::string::npos,"Rejected setter aborts experiment");
}
struct Tracker {std::atomic<int> writes{0};std::thread::id opened,read,wrote,destroyed;};
class CheckedSource final:public CaptureSource {
    std::shared_ptr<Tracker> tracker_;ControlList values_=simulation();
public:
    explicit CheckedSource(std::shared_ptr<Tracker> tracker):tracker_(std::move(tracker)){}
    ~CheckedSource() override{tracker_->destroyed=std::this_thread::get_id();}
    void open() override{tracker_->opened=std::this_thread::get_id();}
    cv::Mat read() override{tracker_->read=std::this_thread::get_id();return cv::Mat(8,8,CV_8UC3,cv::Scalar::all(100));}
    ControlList controls() override{return values_;}
    ControlReply set_control(ControlRequest r) override{
        tracker_->wrote=std::this_thread::get_id();++tracker_->writes;
        // Deliberately report quantization/mismatch, proving requested and readback remain distinct.
        values_[control_index(r.id)].reported=r.value+.25;
        return {true,r.value+.25,false,"Fake setter accepted, readback differs"};
    }
};
void queue_bound() {
    struct Gate {std::mutex mutex;std::condition_variable cv;std::atomic<bool> entered{false};bool released=false;std::atomic<int> writes{0};};
    class BlockedSource final:public CaptureSource {
        std::shared_ptr<Gate> gate_;int reads_=0;ControlList values_=simulation();
    public:
        explicit BlockedSource(std::shared_ptr<Gate> gate):gate_(std::move(gate)){}
        void open() override{}
        ControlList controls() override{return values_;}
        ControlReply set_control(ControlRequest) override{++gate_->writes;return {true,-6,false,"test"};}
        cv::Mat read() override {
            if(reads_++) {
                std::unique_lock<std::mutex> lock(gate_->mutex);gate_->entered=true;
                if(!gate_->cv.wait_for(lock,3s,[this]{return gate_->released;}))throw std::runtime_error("Control queue gate timeout");
            }
            return cv::Mat(4,4,CV_8UC3,cv::Scalar::all(100));
        }
    };
    auto gate=std::make_shared<Gate>();CaptureSession session;session.start({},std::make_unique<BlockedSource>(gate));
    until(session,[&](const auto& status){return gate->entered && status.state==CaptureState::Running;});
    ControlCommand command;command.request={ControlId::Exposure,-6,false};
    for(int i=0;i<8;++i)require(session.submit_control(command),"Eight pending commands accepted");
    require(!session.submit_control(command),"Ninth command rejected without overwriting older requests");
    session.request_stop();{std::lock_guard<std::mutex> lock(gate->mutex);gate->released=true;}gate->cv.notify_one();session.stop();
    require(gate->writes==0,"Stop discards pending control writes");
}
void lifecycle() {
    CaptureSession session;require(!session.submit_control({}),"No controls while stopped");
    auto tracker=std::make_shared<Tracker>();session.start({},std::make_unique<CheckedSource>(tracker));
    until(session,[](const auto& s){return s.latest!=nullptr;});
    ControlCommand set;set.request={ControlId::Exposure,-6,false};require(session.submit_control(set),"Control request queued");
    auto applied=until(session,[](const auto& s){return s.controls && s.controls->revision>0;});
    require(applied.controls->values[0].requested==-6 && applied.controls->values[0].reported==-5.75,"Requested and backend readback separated");
    require(!applied.controls->physical_behavior_verified,"Setter success never implies physical verification");
    set.request.value=std::numeric_limits<double>::quiet_NaN();require(!session.submit_control(set),"Nonfinite command rejected before queue");
    set.request.value=-6;
    int sent=0;const auto deadline=Clock::now()+5s;
    while(sent<130 && Clock::now()<deadline) {if(session.submit_control(set))++sent;else std::this_thread::sleep_for(1ms);}
    require(sent==130,"History stress requests dispatched");
    auto bounded=until(session,[](const auto& s){return s.controls && s.controls->revision==131;});
    require(bounded.controls->history.size()==120 && bounded.controls->dropped_history==11,"Oldest history eviction is bounded and counted");
    session.stop();require(tracker->writes==131 && tracker->opened==tracker->wrote && tracker->read==tracker->opened && tracker->destroyed==tracker->opened,"Control/source operations stay on capture worker");
    SourceConfig config;config.scene=SyntheticScene::StaticNoise;config.noise_sigma=0;session.start(config);
    until(session,[](const auto& s){return s.latest!=nullptr;});
    set.request={ControlId::Exposure,-6,false};session.submit_control(set);
    until(session,[](const auto& s){return s.controls && s.controls->revision>=1;});
    ControlCommand ae;ae.kind=ControlCommandKind::StartAutoExposure;ae.static_scene_confirmed=true;ae.target=128;
    require(session.submit_control(ae),"Live simulated AE queued");
    auto done=until(session,[](const auto& s){return s.controls && s.controls->experiment.kind==ExperimentKind::AutoExposure && !s.controls->experiment.active;});
    require(done.controls->experiment.converged && done.controls->experiment.simulated,"Live synthetic AE convergence");
    require(done.controls->experiment.last_feedback && done.controls->experiment.feedback_frame_id && std::abs(done.controls->experiment.last_feedback->brightness-128)<=5,"Terminal convergence feedback retained");
    session.stop();config.scene=SyntheticScene::FocusChart;session.start(config);
    until(session,[](const auto& s){return s.latest!=nullptr;});
    ControlCommand focus;focus.kind=ControlCommandKind::StartFocusSweep;focus.static_scene_confirmed=true;
    require(session.submit_control(focus),"Live simulated focus queued");
    done=until(session,[](const auto& s){return s.controls && s.controls->experiment.kind==ExperimentKind::FocusSweep && !s.controls->experiment.active;});
    require(done.controls->experiment.focus_samples.size()==9 && done.controls->experiment.best_focus==5 && done.controls->experiment.restore_accepted==true,"Live synthetic focus scoring and restore");
    require(done.controls->history.size()<=120,"History remains bounded");
    auto old=done.latest;session.stop();require(old->controls && !old->controls->physical_behavior_verified,"Immutable frame control evidence retained");
    // Stop during an active sweep must restore via the capture thread before terminal state.
    session.start(config);until(session,[](const auto& s){return s.latest!=nullptr;});session.submit_control(focus);
    until(session,[](const auto& s){return s.controls && s.controls->experiment.active;});session.stop();
    require(session.status().controls->experiment.restore_accepted==true,"Stop cancels sweep and restores initial focus");
}
}
int main(){try{cv::setNumThreads(1);com_apartments();validation_and_white_balance();decisions();queue_bound();lifecycle();std::cout<<"PASS: COM ownership (Windows), controls/ranges/units, WB, AE, focus sweep/cancel/restore, readback distinction, worker lifecycle\n";return 0;}
catch(const std::exception& e){std::cerr<<"FAIL: "<<e.what()<<'\n';return 1;}}
