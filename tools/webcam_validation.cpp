// Opt-in hardware check: never run by CTest. Uses the product workers and reports.
#include "workbench/analysis.hpp"
#include "workbench/report.hpp"
#include <opencv2/imgcodecs.hpp>
#include <algorithm>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <thread>
using namespace workbench;
namespace {
void require(bool ok,const char* message) {if(!ok)throw std::runtime_error(message);}
std::shared_ptr<const Frame> next_frame(CaptureSession& c,std::uint64_t after=0) {
    const auto end=Clock::now()+std::chrono::seconds(5);
    while(Clock::now()<end) {
        auto s=c.status();
        if(s.state==CaptureState::Error)throw std::runtime_error(s.error);
        if(s.latest && s.latest->id>after)return s.latest;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    throw std::runtime_error("No new webcam frame within five seconds.");
}
std::shared_ptr<const Frame> settle(CaptureSession& c) {
    auto f=next_frame(c);
    for(int i=0;i<12;++i)f=next_frame(c,f->id);
    return f;
}
bool set_exposure(CaptureSession& c,ControlRequest request) {
    const auto count=c.status().controls->history.size();
    require(c.submit_control({ControlCommandKind::Set,request}),"Control queue rejected request.");
    const auto end=Clock::now()+std::chrono::seconds(5);
    while(Clock::now()<end) {
        const auto s=c.status();
        if(s.controls && s.controls->history.size()>count) {
            const auto& r=s.controls->history.back().reply;
            std::cout<<"Exposure request "<<request.value<<" auto "<<request.automatic
                <<" accepted "<<r.accepted<<" reported "<<(r.reported?std::to_string(*r.reported):"unknown")
                <<" auto "<<(r.reported_auto?(*r.reported_auto?"true":"false"):"unknown")<<" "<<r.message<<std::endl;
            return r.accepted && r.reported_auto==request.automatic && r.reported &&
                (request.automatic || *r.reported==request.value);
        }
        if(s.state==CaptureState::Error)throw std::runtime_error(s.error);
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    return false;
}
std::shared_ptr<const AnalysisResult> analyze(AnalysisSession& a,AnalysisRequest r) {
    const auto frame=r.frame;a.submit(std::move(r));
    const auto end=Clock::now()+std::chrono::seconds(3);
    while(Clock::now()<end) {
        const auto s=a.status();
        if(!s.busy && s.latest && s.latest->request.frame==frame) {
            require(s.latest->error.empty(),"Image analysis failed.");return s.latest;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    throw std::runtime_error("Analysis deadline exceeded.");
}
}
int main(int argc,char** argv) {
    if(argc!=4 || std::string(argv[1])!="--fixed-scene-confirmed") {
        std::cerr<<"Usage: webcam_validation --fixed-scene-confirmed CAMERA_INDEX NEW_OUTPUT_DIRECTORY\n"
            <<"Writes exposure/AE; restores initial mode/value on normal/exception paths.\n"
            <<"Driver hangs/process termination can prevent restore. No calibrated physical claims.\n";return 2;
    }
    cv::setNumThreads(1);CaptureSession capture;
    std::optional<ControlRequest> original;bool restore_needed=false;std::ofstream log;
    try {
        std::size_t consumed=0;const std::string index_arg=argv[2];
        const int index=std::stoi(index_arg,&consumed);
        require(consumed==index_arg.size() && index>=0,"Invalid camera index.");
        const std::filesystem::path output=argv[3];
        require(std::filesystem::create_directory(output),"Output must be new under an existing parent.");
        log.open(output/"validation.txt");require(log.is_open(),"Cannot open validation log.");
        log<<"Real webcam; fixed scene acknowledged. Settling: 12 observed frames (heuristic).\n"
            <<"Temporal variation includes possible motion/flicker/internal ISP, not isolated sensor noise.\n"<<std::flush;
        SourceConfig config;config.kind=SourceKind::Webcam;config.camera_index=index;
        require(capture.start(config),"Start rejected.");auto frame=settle(capture);
        const auto controls=capture.status().controls;
        require(controls && controls->initialized,"Control discovery not initialized.");
        const auto exposure=controls->values[control_index(ControlId::Exposure)];
        require(exposure.supported && exposure.manual_supported && exposure.reported && exposure.reported_auto,
            "Manual exposure with known original readback/mode required.");
        original=ControlRequest{ControlId::Exposure,*exposure.reported,*exposure.reported_auto};
        require(valid_control_request(exposure,*original),"Cannot restore original exposure mode.");
        log<<"Original exposure "<<original->value<<" auto "<<original->automatic<<'\n'<<std::flush;
        restore_needed=true;
        const bool manual=set_exposure(capture,{ControlId::Exposure,original->value,false});
        log<<"Manual exposure confirmed "<<manual<<"; if false, controlled noise and AE are skipped.\n"<<std::flush;
        frame=settle(capture);const auto reference=frame;const cv::Mat pixels=frame->bgr.clone();
        AnalysisSession analysis;AnalysisRequest request;
        request.frame=frame;request.software_white_balance=true;
        auto full=analyze(analysis,request);const auto path=save_analysis(*full,output/"baseline");
        require(cv::norm(cv::imread((path.parent_path()/"frame.png").string()),pixels,cv::NORM_INF)==0,"PNG roundtrip changed pixels.");
        log<<"Baseline mean "<<full->metrics->mean<<" PNG roundtrip exact\n";
        request.reference=reference;request.roi=cv::Rect(frame->bgr.cols/4,frame->bgr.rows/4,frame->bgr.cols/2,frame->bgr.rows/2);
        request.noise_request=manual?1:0;request.static_scene_confirmed=manual;
        std::shared_ptr<const AnalysisResult> result;
        for(int i=0;i<32;++i) {
            frame=next_frame(capture,frame->id);request.frame=frame;result=analyze(analysis,request);
        }
        if(manual)require(result->noise.complete,"32-frame temporal measurement did not complete.");
        require(result->white_balance.has_value() && result->reference_metrics.has_value(),"WB/reference missing.");
        require(cv::norm(reference->bgr,pixels,cv::NORM_INF)==0,"Published reference mutated.");
        save_analysis(*result,output/"roi-noise");
        log<<"ROI pixels "<<result->metrics->pixels<<" reference immutable\n";
        if(manual)log<<"Temporal samples "<<result->noise.samples<<" RMS DN "<<result->noise.rms_dn<<'\n';
        else log<<"Controlled temporal noise SKIPPED: manual mode unconfirmed; samples=0 is not a zero-noise measurement.\n";
        log<<std::flush;
        const double darker=quantize_control(exposure,std::max(exposure.minimum,original->value-2*exposure.step));
        require(darker<original->value,"No darker exposure available.");
        const bool dark_confirmed=set_exposure(capture,{ControlId::Exposure,darker,false});
        frame=settle(capture);request={};request.frame=frame;request.reference=reference;
        auto dark=analyze(analysis,request);save_analysis(*dark,output/"darker");
        log<<"Exposure request "<<darker<<" confirmed "<<dark_confirmed<<" mean "<<dark->metrics->mean
            <<" (image observation, not calibrated shutter verification; auto/motion may confound response)\n"<<std::flush;
        if(manual && dark_confirmed && exposure.log2_exposure) {
        ControlCommand ae;ae.kind=ControlCommandKind::StartAutoExposure;
        ae.target=std::clamp(full->metrics->mean,16.0,235.0);ae.static_scene_confirmed=true;
        require(capture.submit_control(ae),"AE command rejected.");
        bool finished=false;const auto end=Clock::now()+std::chrono::seconds(13);
        while(Clock::now()<end) {
            const auto state=capture.status();require(state.state!=CaptureState::Error,"Capture failed during AE.");
            const auto& e=state.controls->experiment;
            if(e.kind==ExperimentKind::AutoExposure && !e.active) {
                log<<"AE converged "<<e.converged<<" iterations "<<e.iterations<<" target "<<e.target<<" message "<<e.message<<'\n'<<std::flush;
                finished=true;break;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        require(finished,"AE did not finish in budget.");
        frame=settle(capture);request.frame=frame;save_analysis(*analyze(analysis,request),output/"ae");
        }else log<<"AE SKIPPED: manual exposure readback/log2 prerequisites not established.\n";
        require(set_exposure(capture,*original),"RESTORE FAILED: inspect camera exposure manually.");restore_needed=false;
        frame=settle(capture);request.frame=frame;save_analysis(*analyze(analysis,request),output/"restored");
        log<<"Original exposure mode restored; auto value may vary. Physical behavior unverified.\n";
        capture.stop();log<<"PASS: workflow completed; inspect individual measurements/AE outcome.\n"<<std::flush;
        require(log.good(),"Validation log write failed.");return 0;
    }catch(const std::exception& e) {
        std::cerr<<e.what()<<'\n';
        if(log)log<<"FAIL: "<<e.what()<<'\n'<<std::flush;
        if(restore_needed && original) {
            bool restored=false;try {restored=set_exposure(capture,*original);}catch(...){}
            std::cerr<<"Exception-path restore "<<(restored?"confirmed":"FAILED; inspect camera manually")<<'\n';
            if(log)log<<"Exception-path restore "<<restored<<'\n'<<std::flush;
        }
        capture.stop();return 1;
    }
}
