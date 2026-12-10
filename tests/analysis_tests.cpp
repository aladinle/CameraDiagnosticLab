#include "workbench/analysis.hpp"
#include "workbench/report.hpp"
#include <opencv2/imgcodecs.hpp>
#include <algorithm>
#include <cmath>
#include <fstream>
#include <iostream>
#include <limits>
#include <numeric>
#include <stdexcept>
using namespace workbench;
namespace {
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
void near(double value, double expected, double tolerance, const char* message) {
    require(std::isfinite(value) && std::abs(value-expected) <= tolerance, message);
}
std::shared_ptr<const AnalysisResult> wait(AnalysisSession& session, const std::function<bool(const AnalysisResult&)>& done) {
    const auto deadline = Clock::now() + std::chrono::seconds(5);
    while (Clock::now() < deadline) {
        auto state = session.status();
        if (state.latest && done(*state.latest)) return state.latest;
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    throw std::runtime_error("Analysis worker timeout");
}
void metrics() {
    cv::Mat flat(8,8,CV_8UC3,cv::Scalar(100,100,100));
    auto m = analyze_image(flat);
    near(m.mean,100,0,"Flat mean"); near(m.spatial_stddev,0,0,"Flat spatial stddev");
    near(m.laplacian_variance,0,0,"Flat sharpness"); require(m.histogram[100]==64,"Flat histogram");
    cv::Mat ramp(16,16,CV_8UC3);
    for (int i=0;i<256;++i) ramp.at<cv::Vec3b>(i/16,i%16) = cv::Vec3b(i,i,i);
    m = analyze_image(ramp);
    require(std::all_of(m.histogram.begin(),m.histogram.end(),[](auto n){return n==1;}),"Ramp histogram bins");
    near(m.mean,127.5,1e-9,"Ramp mean"); near(m.spatial_stddev,std::sqrt(65535.0/12),1e-9,"Ramp population stddev");
    near(m.shadow_percent,600.0/256,1e-9,"Inclusive shadow threshold");
    near(m.highlight_percent,600.0/256,1e-9,"Inclusive highlight threshold");
    cv::Mat checker(2,2,CV_8UC3,cv::Scalar(0,0,0));
    checker.at<cv::Vec3b>(0,1)=checker.at<cv::Vec3b>(1,0)=cv::Vec3b(255,255,255);
    m=analyze_image(checker); near(m.laplacian_variance,1040400,1e-6,"Known four-neighbor Laplacian variance");
    cv::Mat parent(10,12,CV_8UC3,cv::Scalar(255,255,255));
    parent(cv::Rect(2,2,5,5)).setTo(cv::Scalar(80,80,80));
    m=analyze_image(parent,cv::Rect(3,3,3,3));
    near(m.mean,80,0,"ROI mean"); near(m.laplacian_variance,0,0,"ROI border isolated from parent");
    require(m.pixels==9 && m.roi==cv::Rect(3,3,3,3),"ROI coordinates");
    near(analyze_image(parent(cv::Rect(2,2,5,5))).mean,80,0,"Strided input");
    near(analyze_image(flat,cv::Rect(0,0,1,1)).laplacian_variance,0,0,"One-pixel ROI");
    cv::Mat red(2,2,CV_8UC3,cv::Scalar(0,0,255)); near(analyze_image(red).mean,76,0,"BGR grayscale convention");
    for (const auto& roi : {cv::Rect(-1,0,1,1),cv::Rect(0,0,0,1),cv::Rect(7,7,2,2),cv::Rect(std::numeric_limits<int>::max(),0,1,1)}) {
        bool failed=false; try { analyze_image(flat,roi); } catch (const std::invalid_argument&) { failed=true; }
        require(failed,"Invalid ROI rejected");
    }
    for (const auto& invalid : {cv::Mat(),cv::Mat(2,2,CV_8UC1),cv::Mat(2,2,CV_32FC3)}) {
        bool failed=false; try { analyze_image(invalid); } catch (const std::invalid_argument&) { failed=true; }
        require(failed,"Invalid input rejected");
    }
}
void noise() {
    TemporalNoise measurement;
    cv::Mat image(4,4,CV_8UC3);
    for (std::uint64_t i=0;i<32;++i) {
        image.setTo(cv::Scalar::all(i%2 ? 102 : 100));
        measurement.add(image,{0,0,4,4},1,i);
        measurement.add(image,{0,0,4,4},1,i); // Duplicate frame is not another sample.
    }
    require(measurement.result().samples==32 && measurement.result().complete,"Noise sample count");
    near(measurement.result().rms_dn,std::sqrt(32.0/31),1e-9,"Per-pixel sample variance");
    measurement.reset();
    image.setTo(cv::Scalar::all(100)); image.at<cv::Vec3b>(0,0)=cv::Vec3b(250,250,250);
    for (std::uint64_t i=0;i<32;++i) measurement.add(image,{0,0,4,4},1,i);
    near(measurement.result().rms_dn,0,0,"Static scene texture is not temporal noise");
    require(analyze_image(image).spatial_stddev>0,"Spatial texture test control");
    for (int change=0;change<3;++change) {
        measurement.reset(); measurement.add(image,{0,0,4,4},1,0);
        auto next=change==2 ? cv::Mat(5,5,CV_8UC3,cv::Scalar::all(100)) : image;
        measurement.add(next,change==0 ? cv::Rect(0,0,3,3) : cv::Rect(0,0,4,4),change==1 ? 2 : 1,1);
        require(!measurement.result().error.empty(),"ROI/run/size change cancels noise");
    }
    auto a=synthetic_noise_frame(3,8,12345), b=synthetic_noise_frame(3,8,12345);
    require(cv::norm(a,b,cv::NORM_INF)==0,"Seeded noise reproducible");
    require(cv::norm(a,synthetic_noise_frame(4,8,12345),cv::NORM_INF)>0,"Noise advances by frame index");
    near(analyze_image(synthetic_noise_frame(7,0,12345)).spatial_stddev,0,0,"Zero sigma control");
    measurement.reset();
    for (std::uint64_t i=0;i<32;++i) measurement.add(synthetic_noise_frame(i,8,12345),{0,0,32,32},1,i);
    near(measurement.result().rms_dn,8,0.2,"Controlled simulated sigma recovered");
}
void worker_and_export() {
    auto frame=std::make_shared<Frame>(); frame->bgr=cv::Mat(8,8,CV_8UC3,cv::Scalar::all(102)); frame->run_id=1;
    auto reference=std::make_shared<Frame>(); reference->bgr=cv::Mat(8,8,CV_8UC3,cv::Scalar::all(100)); reference->run_id=1;
    AnalysisSession session;
    session.submit({frame,reference,cv::Rect(1,1,4,4),0});
    auto result=wait(session,[](const auto& r){return r.metrics.has_value();});
    require(result->reference_metrics.has_value(),"Reference metrics computed");
    near(result->metrics->mean-result->reference_metrics->mean,2,0,"Before-after brightness comparison");
    auto original=frame->bgr.clone();
    for (int i=0;i<100;++i) session.submit({frame,{},cv::Rect(0,0,2,2),0});
    session.submit({frame,{},cv::Rect(-1,0,1,1),0});
    wait(session,[](const auto& r){return !r.error.empty();});
    session.submit({frame,reference,{},0});
    result=wait(session,[](const auto& r){return r.metrics && r.metrics->pixels==64 && r.request.reference;});
    require(cv::norm(original,frame->bgr,cv::NORM_INF)==0,"Worker does not mutate frame");
    const auto directory=std::filesystem::temp_directory_path()/ ("workbench-analysis-"+std::to_string(Clock::now().time_since_epoch().count()));
    auto report=save_analysis(*result,directory);
    auto decoded=cv::imread((report.parent_path()/"frame.png").string());
    require(decoded.size()==frame->bgr.size() && cv::norm(decoded,frame->bgr,cv::NORM_INF)==0,"Export original pixels");
    require(std::filesystem::exists(report.parent_path()/"reference.png"),"Reference image exported");
    std::ifstream file(report); std::string json((std::istreambuf_iterator<char>(file)),{}); file.close();
    require(json.find("\"mean_dn\":102")!=std::string::npos && json.find("\"mean_dn\":100")!=std::string::npos,"Both metric sets exported");
    require(json.find("\"histogram\":[")!=std::string::npos && json.find("\"temporal_variation\":")!=std::string::npos,"Histogram and noise exported");
    // Unused synthetic config must never imply webcam controls or emit NaN in JSON.
    auto source_frame=std::make_shared<Frame>(*frame); // New fixture; published frames stay immutable.
    AnalysisResult source_result=*result; source_result.request.frame=source_frame;
    source_frame->source.kind=SourceKind::Webcam;
    source_frame->source.noise_sigma=std::numeric_limits<double>::quiet_NaN();
    auto webcam_report=save_analysis(source_result,directory);
    std::ifstream webcam_file(webcam_report); std::string webcam_json((std::istreambuf_iterator<char>(webcam_file)),{}); webcam_file.close();
    require(webcam_json.find("\"synthetic_settings\":null")!=std::string::npos && webcam_json.find(":nan")==std::string::npos && webcam_json.find(":-nan")==std::string::npos,"No unapplied webcam noise settings");
    source_frame->source.kind=SourceKind::Synthetic;
    auto bars_report=save_analysis(source_result,directory);
    std::ifstream bars_file(bars_report); std::string bars_json((std::istreambuf_iterator<char>(bars_file)),{}); bars_file.close();
    require(bars_json.find("\"configured_sigma_dn\":null")!=std::string::npos && bars_json.find(":nan")==std::string::npos && bars_json.find(":-nan")==std::string::npos,"No unapplied moving-bars noise settings");
    source_frame.reset();
    AnalysisResult invalid=*result; invalid.error="quoted \"line\"\nnext";
    auto escaped=save_analysis(invalid,directory);
    std::ifstream escaped_file(escaped); std::string encoded((std::istreambuf_iterator<char>(escaped_file)),{}); escaped_file.close();
    require(encoded.find("\\\"line\\\"\\u000anext")!=std::string::npos,"JSON error string escaped");
    const auto before=std::distance(std::filesystem::directory_iterator(directory),std::filesystem::directory_iterator{});
    invalid.request.reference=std::make_shared<Frame>();
    bool failed=false; try {save_analysis(invalid,directory);} catch(const std::exception&) {failed=true;}
    require(failed,"Reference export failure surfaced");
    require(std::distance(std::filesystem::directory_iterator(directory),std::filesystem::directory_iterator{})==before,"Failed report bundle cleaned");
    std::filesystem::remove_all(directory);
    // Hardware-free async noise collection, using unique immutable frame objects.
    for (std::uint64_t i=0;i<32;++i) {
        auto sample=std::make_shared<Frame>(); sample->bgr=frame->bgr; sample->run_id=2; sample->id=i;
        session.submit({sample,{}, {},1,true});
        wait(session,[i](const auto& r){return r.request.frame->run_id==2 && r.request.frame->id==i;});
    }
    auto done=session.status().latest;
    require(done->noise.complete && done->noise.samples==32,"Worker temporal collection completes");
    near(done->noise.rms_dn,0,0,"Worker static temporal result");
    // A user control write or backend auto-mode/readback change invalidates a collecting experiment.
    for(int change=0;change<2;++change) {
        auto c1=std::make_shared<ControlState>();c1->initialized=true;c1->revision=1;c1->values[0].reported=-4;c1->values[0].reported_auto=false;
        auto first=std::make_shared<Frame>(*frame);first->run_id=3+change;first->id=0;first->controls=c1;
        session.submit({first,{}, {},static_cast<std::uint64_t>(2+change),true});
        wait(session,[change](const auto& r){return r.request.frame->run_id==static_cast<std::uint64_t>(3+change) && r.noise.samples==1;});
        auto c2=std::make_shared<ControlState>(*c1);
        if(change==0)++c2->revision;else c2->values[0].reported_auto=true;
        auto second=std::make_shared<Frame>(*first);second->id=1;second->controls=c2;
        session.submit({second,{}, {},static_cast<std::uint64_t>(2+change),true});
        auto canceled=wait(session,[](const auto& r){return !r.noise.error.empty();});
        require(canceled->noise.error.find("control revision/readback")!=std::string::npos && !canceled->noise.complete,"Controls cancel active noise collection");
        require(canceled->noise_controls==c1,"Noise retains original control evidence");
    }

}
}
int main() {
    try {cv::setNumThreads(1); metrics(); noise(); worker_and_export();
        std::cout<<"PASS: exact metrics, ROI, temporal controls, async lifecycle, comparison, PNG/JSON export\n"; return 0;}
    catch(const std::exception& e) {std::cerr<<"FAIL: "<<e.what()<<'\n';return 1;}
}
