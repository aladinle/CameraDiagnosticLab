#include "workbench/diagnostics.hpp"
#include "workbench/camera_devices.hpp"
#include "workbench/json.hpp"
#include <charconv>
#include <iostream>
#include <stdexcept>
#include <string>

using namespace workbench;
namespace {
int number(const std::string& text) {
    int value=0;const auto result=std::from_chars(text.data(),text.data()+text.size(),value);
    if(result.ec!=std::errc{} || result.ptr!=text.data()+text.size()) throw std::invalid_argument("Expected integer: "+text);
    return value;
}
}
int diagnostic_main(int argc,char** argv) {
    try {
        cv::setNumThreads(1);
        if(argc==2 && std::string(argv[1])=="--list-cameras") {
            const auto catalog=enumerate_cameras();
            std::cout<<"{\"schema_version\":1,\"complete\":"<<(catalog.complete?"true":"false")<<",\"error\":";
            json_string(std::cout,catalog.error);std::cout<<",\"devices\":[";
            for(std::size_t i=0;i<catalog.devices.size();++i) {
                if(i)std::cout<<',';
                const auto& c=catalog.devices[i];
                std::cout<<"{\"index\":"<<c.index<<",\"name\":";json_string(std::cout,c.name);
                std::cout<<",\"identity\":";json_string(std::cout,c.identity);
                std::cout<<",\"selectable\":"<<(selectable_camera(catalog,c)?"true":"false")<<'}';
            }
            std::cout<<"]}\n";return catalog.complete && catalog.error.empty()?0:2;
        }
        DiagnosticConfig c;std::filesystem::path output="captures/diagnostics";
        for(int i=1;i<argc;++i) {
            const std::string key=argv[i];
            if(key=="--help") {
                std::cout<<"camera_diagnostics [--source synthetic|webcam] [--camera-index N] [--device-path /dev/videoN] [--scene moving|static|focus]\n"
                    "  --output DIR --duration-ms N --cycles N --startup-ms N --gap-ms N\n"
                    "  --expect-motion --frozen-frames N --frozen-epsilon DN --recover\n"
                    "  --noise-sigma DN --seed N --open-error --error-at N --empty-at N --freeze-at N\n"
                    "  --delay-every N --delay-ms N\n"
                    "  --list-cameras (standalone read-only Windows device metadata JSON; no capture)\n"
                    "Exit: 0 passed, 1 diagnostic finding, 2 invalid config/I/O. Faults synthetic-only.\n"
                    "Use scripts/run_diagnostics.py for a hard subprocess deadline.\n";return 0;
            }
            if(key=="--expect-motion") {c.expect_motion=true;continue;}
            if(key=="--recover") {c.recover=true;continue;}
            if(key=="--open-error") {c.faults.open_error=true;continue;}
            if(i+1==argc) throw std::invalid_argument("Missing value for "+key);
            const std::string value=argv[++i];
            if(key=="--output") output=std::filesystem::u8path(value);
            else if(key=="--device-path") c.source.device_path=value;
            else if(key=="--source") {
                if(value!="synthetic" && value!="webcam") throw std::invalid_argument("Unknown source");
                c.source.kind=value=="synthetic" ? SourceKind::Synthetic : SourceKind::Webcam;
            } else if(key=="--scene") {
                if(value!="moving" && value!="static" && value!="focus") throw std::invalid_argument("Unknown scene");
                c.source.scene=value=="moving" ? SyntheticScene::MovingBars : value=="static" ? SyntheticScene::StaticNoise : SyntheticScene::FocusChart;
            } else if(key=="--duration-ms") c.duration_ms=number(value);
            else if(key=="--cycles") c.cycles=number(value);
            else if(key=="--startup-ms") c.startup_ms=number(value);
            else if(key=="--gap-ms") c.gap_ms=number(value);
            else if(key=="--frozen-frames") c.frozen_frames=number(value);
            else if(key=="--camera-index") c.source.camera_index=number(value);
            else if(key=="--error-at") c.faults.error_at=number(value);
            else if(key=="--empty-at") c.faults.empty_at=number(value);
            else if(key=="--freeze-at") c.faults.freeze_at=number(value);
            else if(key=="--delay-every") c.faults.delay_every=number(value);
            else if(key=="--delay-ms") c.faults.delay_ms=number(value);
            else if(key=="--seed") {const auto seed=number(value);if(seed<0) throw std::invalid_argument("Seed must be nonnegative");c.source.seed=static_cast<std::uint64_t>(seed);}
            else if(key=="--noise-sigma" || key=="--frozen-epsilon") {
                std::size_t used=0;const double n=std::stod(value,&used);
                if(used!=value.size()) throw std::invalid_argument("Invalid numeric suffix");
                if(key=="--noise-sigma") c.source.noise_sigma=n;else c.frozen_epsilon=n;
            } else throw std::invalid_argument("Unknown option: "+key);
        }
        validate_diagnostic_config(c);
        std::filesystem::create_directories(output);
        std::filesystem::path dir;
        const auto ticks=std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
        for(int i=0;i<100;++i) {
            auto candidate=output/("diagnostic-"+std::to_string(ticks)+"-"+std::to_string(i));
            if(std::filesystem::create_directory(candidate)) {dir=std::move(candidate);break;}
        }
        if(dir.empty()) throw std::runtime_error("Could not reserve unique diagnostic directory");
        std::cout<<"Evidence: "<<dir.u8string()<<std::endl;
        CaptureSession session;std::vector<DiagnosticRun> runs;
        write_diagnostic_report(c,runs,dir);
        bool passed=true;
        auto capture=[&](bool recovery) {
            const auto active_dir=dir/("active-run-"+std::to_string(runs.size()));
            std::filesystem::create_directory(active_dir);
            return run_diagnostic(session,c,recovery,[&](const DiagnosticRun& active) {
                std::vector<DiagnosticRun> snapshot{active};
                write_diagnostic_report(c,snapshot,active_dir); // Separate incomplete checkpoint; final evidence has its own paths.
            });
        };
        for(int i=0;i<c.cycles;++i) {
            std::cout<<"Cycle "<<i+1<<"/"<<c.cycles<<std::endl;
            runs.push_back(capture(false));passed=passed && runs.back().passed();
            const bool recover=c.recover && !runs.back().passed();
            write_diagnostic_report(c,runs,dir);
            if(recover) {
                std::cout<<"Clean restart/recovery (injection disabled)"<<std::endl;
                runs.push_back(capture(true));passed=passed && runs.back().passed();
                write_diagnostic_report(c,runs,dir);
            }
        }
        write_diagnostic_report(c,runs,dir,true);
        std::cout<<(passed ? "PASS" : "FAIL (see structured findings)")<<std::endl;
        return passed ? 0 : 1;
    } catch(const std::exception& e) {std::cerr<<"Diagnostic error: "<<e.what()<<'\n';return 2;}
}
#ifdef _WIN32
int wmain(int argc,wchar_t** argv) {
    // Windows supplies UTF-16; convert explicitly before handling UTF-8 paths/options.
    std::vector<std::string> values;std::vector<char*> pointers;
    for(int i=0;i<argc;++i) values.push_back(std::filesystem::path(argv[i]).u8string());
    for(auto& value:values) pointers.push_back(value.data());
    return diagnostic_main(argc,pointers.data());
}
#else
int main(int argc,char** argv) {return diagnostic_main(argc,argv);}
#endif
