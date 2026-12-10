#include "workbench/diagnostics.hpp"
#include <opencv2/core.hpp>
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace workbench {
namespace {
double ms(Clock::duration value) {return std::chrono::duration<double,std::milli>(value).count();}
class FaultSource final : public CaptureSource {
    std::unique_ptr<CaptureSource> source_;
    DiagnosticFaults faults_;
    int index_ = 0;
    cv::Mat frozen_;
public:
    FaultSource(SourceConfig config, DiagnosticFaults faults) : source_(make_source(config)), faults_(faults) {}
    void open() override {
        if(faults_.open_error) throw std::runtime_error("INJECTED synthetic open error");
        source_->open();
    }
    cv::Mat read() override {
        const int index=index_++;
        if(faults_.delay_every && (index+1)%faults_.delay_every==0)
            std::this_thread::sleep_for(std::chrono::milliseconds(faults_.delay_ms));
        if(index==faults_.error_at) throw std::runtime_error("INJECTED synthetic read error at attempt "+std::to_string(index));
        if(index==faults_.empty_at) return {};
        if(faults_.freeze_at>=0 && index>=faults_.freeze_at) {
            if(frozen_.empty()) frozen_=source_->read().clone();
            return frozen_;
        }
        return source_->read();
    }
    ControlList controls() override {return source_->controls();}
    std::string control_backend() const override {return source_->control_backend();}
    std::string control_identity() const override {return source_->control_identity();}
};
}
bool DiagnosticFaults::enabled() const {return open_error || error_at>=0 || empty_at>=0 || freeze_at>=0 || delay_every>0 || delay_ms>0;}
bool DiagnosticRun::passed() const {return workers_joined && observed>0 && !missing && !delayed && !frozen_suspected && !capture_error;}
void validate_diagnostic_config(const DiagnosticConfig& c) {
    if(c.duration_ms<1 || c.duration_ms>600000 || c.cycles<1 || c.cycles>100 ||
       static_cast<long long>(c.duration_ms)*c.cycles*(c.recover ? 2 : 1)>600000)
        throw std::invalid_argument("Duration/cycles exceed limits: 1..600000 ms, 1..100 cycles, <=600000 ms total (including possible recovery).");
    if(c.startup_ms<1 || c.startup_ms>10000 || c.gap_ms<1 || c.gap_ms>10000 || c.frozen_frames<2 || c.frozen_frames>10000 ||
       !std::isfinite(c.frozen_epsilon) || c.frozen_epsilon<0 || c.frozen_epsilon>255)
        throw std::invalid_argument("Invalid startup/gap timeout, frozen frame count or finite epsilon.");
    if(c.source.camera_index<0 || !std::isfinite(c.source.noise_sigma) || c.source.noise_sigma<0 || c.source.noise_sigma>32)
        throw std::invalid_argument("Invalid camera index or synthetic noise sigma.");
    if(c.source.device_path.size()>4096 || c.source.device_path.find('\0')!=std::string::npos)
        throw std::invalid_argument("Invalid device path.");
    const auto& f=c.faults;
    if(f.error_at< -1 || f.empty_at< -1 || f.freeze_at< -1 || f.error_at>1000000 || f.empty_at>1000000 || f.freeze_at>1000000 ||
       f.delay_ms<0 || f.delay_ms>5000 || f.delay_every<0 || f.delay_every>1000000 || ((f.delay_ms>0)!=(f.delay_every>0)))
        throw std::invalid_argument("Invalid synthetic fault schedule; paired delay settings and delay <=5000 ms required.");
    if(c.source.kind!=SourceKind::Synthetic && f.enabled()) throw std::invalid_argument("Fault injection is synthetic-only.");
}
std::unique_ptr<CaptureSource> make_diagnostic_source(const DiagnosticConfig& c,bool inject) {
    validate_diagnostic_config(c);
    if(inject && c.faults.enabled()) return std::make_unique<FaultSource>(c.source,c.faults);
    return make_source(c.source);
}
DiagnosticRun run_diagnostic(CaptureSession& session,const DiagnosticConfig& c,bool recovery,
                              const std::function<void(const DiagnosticRun&)>& checkpoint) {
    validate_diagnostic_config(c);
    DiagnosticRun r;r.recovery=recovery;r.injected=!recovery && c.faults.enabled();
    const auto started=Clock::now();
    auto last_observed=started;
    int equal_streak=0;
    auto event=[&](const std::string& kind,const std::string& detail) {
        DiagnosticEvent e;e.kind=kind;e.detail=detail;e.elapsed_ms=ms(Clock::now()-started);
        if(r.last) {e.frame_id=r.last->id;e.captured_ns=std::chrono::duration_cast<std::chrono::nanoseconds>(r.last->captured_at.time_since_epoch()).count();}
        if(r.events.size()<16) r.events.push_back(std::move(e));
        r.elapsed_ms=ms(Clock::now()-started);
        if(checkpoint && kind!="start" && kind!="stop") checkpoint(r);
    };
    if(!session.start(c.source,make_diagnostic_source(c,!recovery))) {
        r.capture_error=true;r.error="Capture session could not start";
    }
    event("start",r.injected ? "SYNTHETIC FAULT INJECTION ENABLED" : "No injected faults in this run");
    while(!r.capture_error && ms(Clock::now()-started)<c.duration_ms) {
        const auto status=session.status();
        const auto frame=session.acquire_display_frame(); // Headless consumer, no display submission claimed.
        if(frame && (!r.last || frame->id!=r.last->id)) {
            const auto previous=r.last;r.last=frame;
            ++r.observed;last_observed=Clock::now();
            if(!r.first) {r.first=frame;event("first_frame","First processed frame observed");}
            if(previous) {
                const double gap=ms(frame->captured_at-previous->captured_at);
                r.max_capture_gap_ms=std::max(r.max_capture_gap_ms,gap);
                if(gap>c.gap_ms && !r.delayed) {r.delayed=true;r.finding=frame;event("delayed_observation","Read-completion gap between observed frames exceeded threshold; skipped application frames may contribute");}
                if(frame->id>previous->id+1) r.skipped_ids+=frame->id-previous->id-1;
                const bool same=frame->bgr.size()==previous->bgr.size() && frame->bgr.type()==previous->bgr.type() &&
                    cv::norm(frame->bgr,previous->bgr,cv::NORM_L1)/(frame->bgr.total()*frame->bgr.channels())<=c.frozen_epsilon;
                if(same) {++r.equal_pairs;++equal_streak;} else equal_streak=0;
                if(c.expect_motion && equal_streak>=c.frozen_frames-1 && !r.frozen_suspected) {
                    r.frozen_suspected=true;r.finding=frame;
                    event("frozen_suspected","Repeated near-identical observed BGR frames while caller expects scene motion; not a confirmed camera fault");
                }
            }
        }
        if(status.state==CaptureState::Error) {
            r.capture_error=true;r.error=status.error;event("capture_error",status.error);break;
        }
        const int threshold=r.first ? c.gap_ms : c.startup_ms;
        if(ms(Clock::now()-last_observed)>threshold && !r.missing) {
            r.missing=true;r.finding=r.last;
            event("missing_observation",r.first ? "No new processed frame observed within gap timeout" : "No first processed frame observed within startup timeout");
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    r.elapsed_ms=ms(Clock::now()-started);
    if(checkpoint) checkpoint(r); // Preserve observed pixels/timestamps before a possibly blocked join.
    const auto stopping=Clock::now();session.stop();r.stop_ms=ms(Clock::now()-stopping);
    r.terminal=session.status();
    r.workers_joined=true;
    if(!r.terminal.error.empty() && !r.capture_error) {r.capture_error=true;r.error=r.terminal.error;event("capture_error",r.error);}
    if(!r.observed && !r.missing) {r.missing=true;event("missing_observation","Run ended without observing any processed frame");}
    r.elapsed_ms=ms(Clock::now()-started);event("stop","Capture and processing workers joined; source released");
    return r;
}
}
