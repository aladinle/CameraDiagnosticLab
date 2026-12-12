#include "workbench/capture_group.hpp"
#include "workbench/analysis.hpp"
#include "workbench/camera_devices.hpp"
#include "workbench/snapshot.hpp"
#include <atomic>
#include <functional>
#include <iostream>
#include <stdexcept>
#include <filesystem>
#include <fstream>
using namespace workbench;
using namespace std::chrono_literals;
namespace {
void require(bool b,const char* m) {if(!b)throw std::runtime_error(m);}
void until(const std::function<bool()>& ready) {
    const auto end=Clock::now()+5s;
    while(Clock::now()<end) {if(ready())return;std::this_thread::sleep_for(1ms);}
    throw std::runtime_error("Group test deadline exceeded.");
}
struct Evidence {std::atomic<int> reads{0},destroyed{0};std::thread::id opened,read,destroy;};
struct Gate {
    std::mutex mutex;std::condition_variable cv;bool released=false;
    std::atomic<bool> entered{false};
    void wait() {entered=true;std::unique_lock<std::mutex> lock(mutex);if(!cv.wait_for(lock,5s,[&]{return released;}))throw std::runtime_error("SIMULATED blocked read deadline");}
    void release() {{std::lock_guard<std::mutex> lock(mutex);released=true;}cv.notify_all();}
};
class Source final:public CaptureSource {
    std::shared_ptr<Evidence> e_;std::shared_ptr<Gate> gate_;bool fail_open_,fail_read_;int color_;
public:
    Source(std::shared_ptr<Evidence> e,int color,std::shared_ptr<Gate> gate={},bool open_error=false,bool read_error=false)
        :e_(std::move(e)),gate_(std::move(gate)),fail_open_(open_error),fail_read_(read_error),color_(color){}
    ~Source() override {e_->destroy=std::this_thread::get_id();++e_->destroyed;}
    void open() override {e_->opened=std::this_thread::get_id();if(fail_open_)throw std::runtime_error("SIMULATED open error");}
    cv::Mat read() override {
        e_->read=std::this_thread::get_id();++e_->reads;if(gate_)gate_->wait();
        if(fail_read_)throw std::runtime_error("SIMULATED disconnect");
        return cv::Mat(12,16,CV_8UC3,cv::Scalar(color_,color_,color_));
    }
};
void bounds_and_identity() {
    CaptureGroup group;SourceConfig a,b;a.kind=b.kind=SourceKind::Webcam;
    a.expected_device_identity="SIMULATED:A";b.expected_device_identity="SIMULATED:B";b.camera_index=1;
    require(group.configure({a,b}),"Distinct identified cameras configured");
    const auto generation=group.generation();
    require(group.configure({a,b}) && group.generation()==generation,"Unchanged config preserves slots");
    require(!group.configure({a,b,a}) && group.size()==2,"Capacity/transaction guard");
    require(!group.configure({a,a}),"Duplicate identity/index rejected");
    b.expected_device_identity=a.expected_device_identity;require(!group.configure({a,b}),"Duplicate identity across indices");
    b.expected_device_identity="SIMULATED:B";b.camera_index=0;require(!group.configure({a,b}),"Duplicate endpoint with differing identity");
    b.camera_index=1;b.expected_device_identity.clear();require(!group.configure({a,b}),"Unknown concurrent webcam identity");
    require(group.configure({b}),"Legacy single numeric source remains supported");
    require(group.configure({}) && group.size()==0 && !group.start(0),"Empty selection cannot start");
}
void parallel_and_failure() {
    CaptureGroup group;SourceConfig a,b;b.seed=2;require(group.configure({a,b}),"Configure two simulated streams");
    auto first=std::make_shared<Evidence>(),second=std::make_shared<Evidence>();auto gate=std::make_shared<Gate>();
    require(group.start(0,std::make_unique<Source>(first,30,gate)) && group.start(1,std::make_unique<Source>(second,90)),"Launch two workers");
    until([&]{return gate->entered && group.session(1).status().stats.captured>=4;});
    require(!group.configure({a}) && !group.session(0).clear_retained(),"Cannot reconfigure/clear active slot");
    const auto before=group.session(1).status().stats.captured;
    group.request_stop_all();
    until([&]{return !capture_active(group.session(1).status().state);});
    require(capture_active(group.session(0).status().state),"Blocked source remains stopping without blocking peer stop");
    gate->release();group.stop_all();
    require(first->destroyed==1 && second->destroyed==1,"Both sources released");
    require(first->opened==first->read && first->opened==first->destroy && second->opened==second->read && second->opened==second->destroy && first->opened!=second->opened,"Worker ownership independent");
    require(before>=4,"Healthy peer advanced during blocked read");
    first=std::make_shared<Evidence>();
    require(group.start(0,std::make_unique<Source>(first,0,std::shared_ptr<Gate>{},true)),"Start failing source asynchronously");
    require(group.start(1),"Restart healthy peer");
    until([&]{return group.session(0).status().state==CaptureState::Error && group.session(1).status().stats.captured>=3;});
    require(group.session(1).status().error.empty(),"Open failure isolated");
    const auto running=group.session(1).status().run_id;
    require(group.start_all()==1 && group.session(1).status().run_id==running,"Start All restarts error only; active peer untouched");
    until([&]{return group.session(0).status().stats.captured>=2;});
    auto frame=group.session(1).status().latest;auto pixels=frame->bgr.clone();
    group.session(0).request_stop();until([&]{return !capture_active(group.session(0).status().state);});
    const auto peer_count=group.session(1).status().stats.captured;
    until([&]{return group.session(1).status().stats.captured>peer_count;});
    require(cv::norm(frame->bgr,pixels,cv::NORM_INF)==0,"Other stream never mutates retained frame");
    auto disconnected=std::make_shared<Evidence>();
    require(group.start(0,std::make_unique<Source>(disconnected,0,std::shared_ptr<Gate>{},false,true)),"Inject returned disconnect");
    until([&]{return group.session(0).status().state==CaptureState::Error;});
    require(capture_active(group.session(1).status().state),"Returned disconnect isolated");
    group.stop_all();
    for(std::size_t i=0;i<2;++i)require(group.session(i).status().stats.queue_high_water<=CaptureSession::queue_capacity,"Per-slot bounded queue");
}
void lifecycle() {
    CaptureGroup group;SourceConfig config;require(group.configure({config,config}),"Two synthetic streams");
    for(int cycle=0;cycle<15;++cycle) {
        require(group.start_all()==2,"Start both idle slots");
        until([&]{return group.session(0).status().latest && group.session(1).status().latest;});
        require(!group.start(0),"Cannot open active slot twice");group.stop_all();
        require(!group.any_active(),"All joined");
    }
    require(group.session(0).status().run_id==15 && group.session(1).status().run_id==15,"Independent monotonic run IDs");
    config.seed=3;require(group.configure({config}) && !group.session(0).status().latest && !group.session(1).status().latest,"Changed selection clears retained slot data");
    require(group.start_all()==1,"Removed slot cannot restart");group.stop_all();
}
void destructor_cancels_all() {
    auto group=std::make_unique<CaptureGroup>();SourceConfig config;group->configure({config,config});
    auto healthy=std::make_shared<Evidence>(),blocked=std::make_shared<Evidence>();auto gate=std::make_shared<Gate>();
    group->start(0,std::make_unique<Source>(healthy,20));group->start(1,std::make_unique<Source>(blocked,60,gate));
    until([&]{return healthy->reads>=3 && gate->entered;});
    std::atomic<bool> peer_released{false};
    std::thread release([&]{
        const auto end=Clock::now()+2s;
        while(Clock::now()<end && !healthy->destroyed)std::this_thread::sleep_for(1ms);
        peer_released=healthy->destroyed==1;gate->release();
    });
    group.reset();release.join();
    require(peer_released && blocked->destroyed==1,"Destructor must request every source stop before joining blocked slot");
}
void detail_context() {
    AnalysisSession analysis;std::shared_ptr<const AnalysisResult> result;
    auto submit=[&](std::uint64_t id,std::uint64_t context) {
        auto frame=std::make_shared<Frame>();frame->run_id=1;frame->id=id;frame->bgr=cv::Mat(3,4,CV_8UC3,cv::Scalar(40,40,40));
        AnalysisRequest r;r.frame=frame;r.noise_request=1;r.static_scene_confirmed=true;r.context_id=context;analysis.submit(r);
        until([&]{result=analysis.status().latest;return result && result->request.frame==frame;});
    };
    for(std::uint64_t id=1;id<=32;++id)submit(id,10);
    require(result->noise.complete,"Initial context noise complete");
    submit(1,11);
    require(result->request.context_id==11 && !result->noise.complete && result->noise.samples==1,"Same run/frame IDs in another slot cannot reuse prior noise");
}
int hardware_pair(const std::filesystem::path& output) {
    require(std::filesystem::create_directory(output),"Hardware output must be a new directory under an existing parent.");
    const auto catalog=enumerate_cameras();
    require(catalog.complete && !catalog.devices.empty() && selectable_camera(catalog,catalog.devices.front()),"A selectable Windows webcam is required.");
    SourceConfig webcam,simulation;webcam.kind=SourceKind::Webcam;
    webcam.camera_index=catalog.devices.front().index;webcam.expected_device_identity=catalog.devices.front().identity;
    simulation.scene=SyntheticScene::StaticNoise;simulation.seed=54321;
    CaptureGroup group;require(group.configure({webcam,simulation}) && group.start_all()==2,"Start real webcam + labeled synthetic peer");
    until([&]{return group.session(0).status().stats.captured>=10 && group.session(1).status().stats.captured>=10;});
    CaptureSession duplicate;require(duplicate.start(webcam),"Duplicate request launched for reservation check");
    until([&]{return duplicate.status().state==CaptureState::Error;});
    require(duplicate.status().error.find("already reserved")!=std::string::npos,"Native backend rejects duplicate camera reservation");
    duplicate.stop();
    const auto first_count=group.session(0).status().stats.captured;
    group.session(1).request_stop();until([&]{return !capture_active(group.session(1).status().state);});
    until([&]{return group.session(0).status().stats.captured>=first_count+10;});
    require(group.start(1),"Restart synthetic peer without restarting webcam");
    const auto end=Clock::now()+std::chrono::seconds(5);
    while(Clock::now()<end) {
        for(std::size_t i=0;i<2;++i) {
            const auto s=group.session(i).status();require(s.error.empty(),"Mixed source capture error");
            group.session(i).acquire_display_frame();
        }
        std::this_thread::sleep_for(5ms);
    }
    const auto frame0=group.session(0).status().latest,frame1=group.session(1).status().latest;
    require(frame0 && frame1,"Both sources produced frames");
    save_snapshot(*frame0,output/"real-webcam");save_snapshot(*frame1,output/"simulated-peer");
    group.stop_all();
    std::ofstream log(output/"result.json");
    log<<"{\"mode\":\"real_webcam_plus_synthetic_simulation\",\"two_real_cameras_verified\":false,\"duplicate_open_rejected\":true,\"webcam_advanced_during_peer_stop\":true,\"slots\":[";
    for(std::size_t i=0;i<2;++i) {
        if(i)log<<',';const auto s=group.session(i).status();require(!capture_active(s.state) && s.error.empty(),"Both slots stopped without error");
        log<<"{\"synthetic\":"<<(i?"true":"false")<<",\"run_id\":"<<s.run_id<<",\"captured\":"<<s.stats.captured<<",\"processed\":"<<s.stats.processed<<",\"processing_drops\":"<<s.stats.processing_drops<<",\"queue_peak\":"<<s.stats.queue_high_water<<'}';
    }
    log<<"]}\n";log.close();require(log.good(),"Hardware evidence write failed");
    std::cout<<"PASS: actual webcam + labeled simulation concurrently; duplicate rejected, peer stop/restart, both joined. NOT two real cameras.\n";return 0;
}
}
int main(int argc,char** argv) {try {cv::setNumThreads(1);
    if(argc==3 && std::string(argv[1])=="--webcam-and-synthetic")return hardware_pair(std::filesystem::u8path(argv[2]));
    require(argc==1,"Use no args for deterministic tests, or --webcam-and-synthetic NEW_ASCII_OUTPUT for opt-in hardware checks.");
    bounds_and_identity();parallel_and_failure();lifecycle();destructor_cancels_all();detail_context();
    std::cout<<"PASS: simulated concurrent capture, independent failure/stop/restart/ownership, bounds and detail-context isolation\n";return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
