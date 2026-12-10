#include "workbench/diagnostics.hpp"
#include "workbench/control_report.hpp"
#include "workbench/json.hpp"
#include <opencv2/imgcodecs.hpp>
#include <fstream>
#include <iomanip>
#include <locale>
#include <sstream>
#include <stdexcept>

namespace workbench {
namespace {
void image(const std::filesystem::path& path,const std::shared_ptr<const Frame>& frame) {
    if(!frame) return;
    std::vector<unsigned char> bytes;
    if(!cv::imencode(".png",frame->bgr,bytes)) throw std::runtime_error("Evidence PNG encoding failed");
    std::ofstream out(path,std::ios::binary);out.exceptions(std::ios::badbit|std::ios::failbit);
    out.write(reinterpret_cast<const char*>(bytes.data()),static_cast<std::streamsize>(bytes.size()));
    out.close();
}
void frame_json(std::ostream& out,const std::shared_ptr<const Frame>& f,const std::string& name) {
    if(!f) {out<<"null";return;}
    out<<"{\"image\":";json_string(out,name);
    out<<",\"run_id\":"<<f->run_id<<",\"frame_id\":"<<f->id<<",\"width\":"<<f->bgr.cols<<",\"height\":"<<f->bgr.rows
       <<",\"captured_ns\":"<<std::chrono::duration_cast<std::chrono::nanoseconds>(f->captured_at.time_since_epoch()).count()
       <<",\"processed_ns\":"<<std::chrono::duration_cast<std::chrono::nanoseconds>(f->processed_at.time_since_epoch()).count()
       <<",\"controls\":";write_controls_json(out,f->controls);out<<'}';
}
}
void write_diagnostic_report(const DiagnosticConfig& c,std::vector<DiagnosticRun>& runs,const std::filesystem::path& dir,bool complete) {
    for(std::size_t i=0;i<runs.size();++i) {
        const auto prefix="run-"+std::to_string(i)+"-";
        auto persist=[&](std::shared_ptr<const Frame>& frame,std::string& cached,const std::string& name) {
            if(!cached.empty())return;
            image(dir/name,frame);
            std::ostringstream metadata;metadata.imbue(std::locale::classic());metadata<<std::setprecision(15)<<std::boolalpha;
            frame_json(metadata,frame,name);cached=metadata.str();frame.reset();
        };
        auto& r=runs[i];persist(r.first,r.first_json,prefix+"first.png");persist(r.last,r.last_json,prefix+"last.png");persist(r.finding,r.finding_json,prefix+"finding.png");
        r.terminal.latest.reset(); // CaptureStatus also owns pixels; keep only scalar terminal evidence across cycles.
    }
    std::ofstream out(dir/"report.json");out.exceptions(std::ios::badbit|std::ios::failbit);
    out.imbue(std::locale::classic());out<<std::setprecision(15)<<std::boolalpha;
    bool passed=!runs.empty();for(const auto& r:runs) passed=passed && r.passed();
    const auto& f=c.faults;
    out<<"{\"schema_version\":1,\"application_version\":\"0.7.0\",\"complete\":"<<complete
       <<",\"passed\":"<<passed<<",\"report_unix_ms\":"<<std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count()
       <<",\"config\":{\"source\":\""<<(c.source.kind==SourceKind::Synthetic ? "synthetic" : "webcam")
       <<"\",\"camera_index\":"<<c.source.camera_index<<",\"device_path\":";
    if(c.source.kind==SourceKind::Webcam && !c.source.device_path.empty())json_string(out,c.source.device_path);else out<<"null";
    out<<",\"selected_capture_backend\":";json_string(out,selected_capture_backend(c.source.kind));out<<",\"scene\":";
    if(c.source.kind==SourceKind::Synthetic) json_string(out,synthetic_scene_name(c.source.scene));else out<<"null";
    out<<",\"noise_sigma\":";if(c.source.kind==SourceKind::Synthetic && c.source.scene==SyntheticScene::StaticNoise) out<<c.source.noise_sigma;else out<<"null";
    out<<",\"seed\":";if(c.source.kind==SourceKind::Synthetic && c.source.scene==SyntheticScene::StaticNoise) out<<c.source.seed;else out<<"null";
    out<<",\"duration_ms\":"<<c.duration_ms<<",\"cycles\":"<<c.cycles<<",\"startup_ms\":"<<c.startup_ms<<",\"gap_ms\":"<<c.gap_ms
       <<",\"frozen_frames\":"<<c.frozen_frames<<",\"frozen_epsilon\":"<<c.frozen_epsilon<<",\"expect_motion\":"<<c.expect_motion
       <<",\"recover\":"<<c.recover<<",\"faults\":{\"simulated\":"<<f.enabled()<<",\"open_error\":"<<f.open_error<<",\"error_at\":"<<f.error_at
       <<",\"empty_at\":"<<f.empty_at<<",\"freeze_at\":"<<f.freeze_at<<",\"delay_every\":"<<f.delay_every<<",\"delay_ms\":"<<f.delay_ms<<"}},\"runs\":[";
    for(std::size_t i=0;i<runs.size();++i) {
        if(i) out<<',';
        const auto& r=runs[i];const auto& p=r.terminal.stats;
        out<<"{\"recovery\":"<<r.recovery<<",\"injected_faults_active\":"<<r.injected<<",\"passed\":"<<r.passed()
           <<",\"observed_frames\":"<<r.observed<<",\"skipped_application_ids\":"<<r.skipped_ids<<",\"near_identical_pairs\":"<<r.equal_pairs
           <<",\"missing_observation\":"<<r.missing<<",\"delayed_observation\":"<<r.delayed<<",\"frozen_suspected\":"<<r.frozen_suspected
           <<",\"capture_error\":"<<r.capture_error<<",\"error\":";json_string(out,r.error);
        out<<",\"elapsed_ms\":"<<r.elapsed_ms<<",\"stop_join_ms\":";
        if(r.workers_joined)out<<r.stop_ms;else out<<"null";
        out<<",\"max_observed_capture_gap_ms\":"<<r.max_capture_gap_ms
           <<",\"workers_joined\":"<<r.workers_joined<<",\"terminal_state\":";
        if(r.workers_joined) json_string(out,state_name(r.terminal.state));else out<<"null";
        out<<",\"pipeline\":";
        if(r.workers_joined) out<<"{\"captured\":"<<p.captured<<",\"processed\":"<<p.processed<<",\"processing_drops\":"<<p.processing_drops
           <<",\"consumer_replacements\":"<<p.display_drops<<",\"shutdown_discards\":"<<p.shutdown_discards<<",\"processing_failures\":"<<p.processing_failures
           <<",\"queue_high_water\":"<<p.queue_high_water<<'}';else out<<"null";
        out<<",\"events\":[";
        for(std::size_t j=0;j<r.events.size();++j) {
            if(j)out<<',';
            const auto& e=r.events[j];out<<"{\"kind\":";json_string(out,e.kind);out<<",\"detail\":";json_string(out,e.detail);
            out<<",\"elapsed_ms\":"<<e.elapsed_ms<<",\"last_observed_frame_id\":"<<e.frame_id<<",\"captured_ns\":"<<e.captured_ns<<'}';
        }
        out<<"],\"first\":"<<r.first_json<<",\"last\":"<<r.last_json<<",\"finding\":"<<r.finding_json<<'}';
    }
    out<<"],\"limitations\":[\"Observed processed frames may skip IDs; gaps do not establish camera or transport losses.\","
       "\"Near-identical BGR images alone cannot distinguish a static scene from a frozen camera. Motion expectation is caller acknowledgment.\","
       "\"Read completion is not sensor exposure; timestamps are steady-clock values within this system.\","
       "\"Cooperative deadlines cannot interrupt blocking backend calls. Use the Python subprocess watchdog for a process deadline.\","
       "\"Physical camera behavior is unverified. Synthetic faults and recovery runs are explicitly labeled.\","
       "\"Reports/images are not crash-atomic; watchdog termination can leave partial evidence.\"]}\n";
    out.close();
}
}
